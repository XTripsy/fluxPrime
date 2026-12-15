#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Core/FluxPrimeBaseManager.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineCompile.h"
#include "FluxPrimePauseTestManager.h"
#include "FluxPrimeStateMachineTestTypes.h"
#include "NativeGameplayTags.h"
#include "UObject/UnrealType.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SMCompileIdle, "FluxPrime.Tests.SMCompile.Idle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SMCompileWalk, "FluxPrime.Tests.SMCompile.Walk");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SMCompileAttack, "FluxPrime.Tests.SMCompile.Attack");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SMCompileDead, "FluxPrime.Tests.SMCompile.Dead");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SMCompileMissing, "FluxPrime.Tests.SMCompile.Missing");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SMCompileNotifyA, "FluxPrime.Tests.SMCompile.NotifyA");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SMCompileNotifyB, "FluxPrime.Tests.SMCompile.NotifyB");

namespace
{
FGameplayTag MakeSyntheticStateTag(int32 Index)
{
	FGameplayTag Tag;
	if (FNameProperty* TagNameProp = FindFProperty<FNameProperty>(FGameplayTag::StaticStruct(), TEXT("TagName")))
	{
		const FName SyntheticName(*FString::Printf(TEXT("FluxPrime.Tests.SMCompile.Synthetic_%d"), Index));
		TagNameProp->SetPropertyValue_InContainer(&Tag, SyntheticName);
	}
	return Tag;
}

FFluxPrimeStateDataEditor MakeStateSlot(FGameplayTag Tag, bool bWithStateStruct = true)
{
	FFluxPrimeStateDataEditor Entry;
	Entry.IdentityState = Tag;
	if (bWithStateStruct)
	{
		Entry.State.InitializeAs<FFluxPrimeRegistryTestState>();
	}
	return Entry;
}

UFluxPrimeStateConfiguration* MakeStateConfig(UObject* Outer, const TArray<FFluxPrimeStateDataEditor>& Entries)
{
	UFluxPrimeStateConfiguration* Config = NewObject<UFluxPrimeStateConfiguration>(Outer);
	Config->StateData = Entries;
	return Config;
}

struct FCustomCompiledArchetypeCopy
{
	TArray<FFluxPrimeStateDataEditor> StateData;
};

struct FTestableTableStateTransition : public FFluxPrimeBaseStateTransition
{
public:
	int32 RegisterWithView(FFluxPrimeTransitionConditionExecute Fn, TConstArrayView<FGameplayTag> GlobalStateTags,
		FInstancedStruct& Data, FGameplayTag From, FGameplayTag To)
	{
		return RegisterTransition(Fn, GlobalStateTags, Data, From, To);
	}

	int32 RegisterWithTable(FFluxPrimeTransitionConditionExecute Fn, const FFluxPrimeGlobalStateTable& Table,
		FInstancedStruct& Data, FGameplayTag From, FGameplayTag To)
	{
		return RegisterTransition(Fn, Table, Data, From, To);
	}

	int32 RegisterWithLegacyCallback(FFluxPrimeTransitionConditionExecute Fn, const FGetStateID& Callback,
		FInstancedStruct& Data, FGameplayTag From, FGameplayTag To)
	{
		return RegisterTransition(Fn, Callback, Data, From, To);
	}
};

struct FBaseManagerProtectedBridge : public UFluxPrimeBaseManager
{
public:
	static void RegisterState(UFluxPrimeBaseManager& Manager, FGameplayTag Tag)
	{
		(Manager.*(&FBaseManagerProtectedBridge::RegisterStateID))(Tag);
	}

	static int32 GetState(const UFluxPrimeBaseManager& Manager, FGameplayTag Tag)
	{
		return (Manager.*(&FBaseManagerProtectedBridge::GetStateID))(Tag);
	}

	static int32 GetCount(const UFluxPrimeBaseManager& Manager)
	{
		return (Manager.*(&FBaseManagerProtectedBridge::GetStateCount))();
	}

	static void ResetStates(UFluxPrimeBaseManager& Manager)
	{
		(Manager.*(&FBaseManagerProtectedBridge::ResetStateTable))();
	}

	static int32 RegisterNotify(UFluxPrimeBaseManager& Manager, FGameplayTag Tag)
	{
		return (Manager.*(&FBaseManagerProtectedBridge::RegisterNotifyTag))(Tag);
	}

	static int32 FindNotify(const UFluxPrimeBaseManager& Manager, FGameplayTag Tag)
	{
		return (Manager.*(&FBaseManagerProtectedBridge::FindNotifyTagID))(Tag);
	}

	static void ResetNotifies(UFluxPrimeBaseManager& Manager)
	{
		(Manager.*(&FBaseManagerProtectedBridge::ResetNotifyTags))();
	}
};

UFluxPrimeBaseManager* GObservedExecutingManager = nullptr;
bool GObservedIsExecutingInsideModule = false;
int32 GObservedExecuteCalls = 0;

void ObserveExecutingModule(FInstancedStruct&, const float, TArray<FFluxPrimeArchetypeDataStore>&)
{
	++GObservedExecuteCalls;
	if (GObservedExecutingManager)
	{
		GObservedIsExecutingInsideModule = GObservedExecutingManager->IsExecutingModules();
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeGlobalStateTableTest,
	"FluxPrime.StateMachine.Compile.GlobalStateTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGlobalStateTableTest::RunTest(const FString& Parameters)
{
	FFluxPrimeGlobalStateTable Table;
	TestTrue(TEXT("Table starts empty"), Table.IsEmpty());
	TestEqual(TEXT("Initial Num is 0"), Table.Num(), 0);
	TestEqual(TEXT("Initial View is empty"), Table.View().Num(), 0);

	TestEqual(TEXT("Invalid tag rejected by RegisterState"), Table.RegisterState(FGameplayTag()), INDEX_NONE);
	TestTrue(TEXT("Table stays empty after invalid tag"), Table.IsEmpty());

	TestEqual(TEXT("First tag gets id 0"), Table.RegisterState(TAG_SMCompileIdle), 0);
	TestEqual(TEXT("Second tag gets id 1"), Table.RegisterState(TAG_SMCompileWalk), 1);
	TestEqual(TEXT("Duplicate tag returns existing id 0"), Table.RegisterState(TAG_SMCompileIdle), 0);
	TestEqual(TEXT("Third unique tag gets id 2"), Table.RegisterState(TAG_SMCompileDead), 2);
	TestEqual(TEXT("Num reflects unique tags"), Table.Num(), 3);
	TestFalse(TEXT("Non-empty table reports IsEmpty == false"), Table.IsEmpty());

	TestEqual(TEXT("FindStateID resolves Walk to 1"), Table.FindStateID(TAG_SMCompileWalk), 1);
	TestEqual(TEXT("FindStateID returns INDEX_NONE for unregistered tag"), Table.FindStateID(TAG_SMCompileMissing), INDEX_NONE);
	TestEqual(TEXT("FindStateID returns INDEX_NONE for invalid tag"), Table.FindStateID(FGameplayTag()), INDEX_NONE);

	TestEqual(TEXT("FindStateTag(0) returns Idle"), Table.FindStateTag(0), FGameplayTag(TAG_SMCompileIdle));
	TestEqual(TEXT("FindStateTag(2) returns Dead"), Table.FindStateTag(2), FGameplayTag(TAG_SMCompileDead));
	TestFalse(TEXT("FindStateTag(-1) returns invalid tag"), Table.FindStateTag(-1).IsValid());
	TestFalse(TEXT("FindStateTag(Num) returns invalid tag"), Table.FindStateTag(3).IsValid());

	const TConstArrayView<FGameplayTag> View = Table.View();
	TestEqual(TEXT("View length matches Num"), View.Num(), 3);
	TestEqual(TEXT("Static FindStateID matches View"), FFluxPrimeGlobalStateTable::FindStateID(View, TAG_SMCompileDead), 2);

	// Sparse view with invalid holes skips holes and matches valid entries cleanly.
	TArray<FGameplayTag> SparseViewTags;
	SparseViewTags.SetNum(5);
	SparseViewTags[2] = TAG_SMCompileWalk;
	SparseViewTags[4] = TAG_SMCompileAttack;
	TestEqual(TEXT("Static FindStateID ignores invalid holes"), FFluxPrimeGlobalStateTable::FindStateID(SparseViewTags, FGameplayTag()), INDEX_NONE);
	TestEqual(TEXT("Static FindStateID resolves sparse Walk at 2"), FFluxPrimeGlobalStateTable::FindStateID(SparseViewTags, TAG_SMCompileWalk), 2);
	TestEqual(TEXT("Static FindStateID resolves sparse Attack at 4"), FFluxPrimeGlobalStateTable::FindStateID(SparseViewTags, TAG_SMCompileAttack), 4);

	Table.Reset();
	TestTrue(TEXT("Reset clears the table"), Table.IsEmpty());
	TestEqual(TEXT("Reset resets Num to 0"), Table.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeStateMachineCompileSuccessTest,
	"FluxPrime.StateMachine.Compile.BuildAndCompileArchetypes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeStateMachineCompileSuccessTest::RunTest(const FString& Parameters)
{
	UObject* Outer = GetTransientPackage();

	// Archetype 0 authors [Idle, Walk]; Archetype 1 authors [Dead, Walk] (reordered & sparse);
	// Archetype 2 authors only [Attack] (sparse).
	UFluxPrimeStateConfiguration* Config0 = MakeStateConfig(Outer, {
		MakeStateSlot(TAG_SMCompileIdle),
		MakeStateSlot(TAG_SMCompileWalk)
	});
	UFluxPrimeStateConfiguration* Config1 = MakeStateConfig(Outer, {
		MakeStateSlot(TAG_SMCompileDead),
		MakeStateSlot(TAG_SMCompileWalk)
	});
	UFluxPrimeStateConfiguration* Config2 = MakeStateConfig(Outer, {
		MakeStateSlot(TAG_SMCompileAttack)
	});

	const TArray<const UFluxPrimeStateConfiguration*> Archetypes = { Config0, Config1, Config2 };

	FFluxPrimeGlobalStateTable StateTable;
	const FFluxPrimeStateMachineCompileResult BuildResult =
		FluxPrimeStateMachineCompile::BuildGlobalStateTable(Archetypes, StateTable);

	TestTrue(TEXT("BuildGlobalStateTable succeeds"), BuildResult.bSuccess);
	TestEqual(TEXT("BuildGlobalStateTable emits 0 errors"), BuildResult.Errors.Num(), 0);
	TestEqual(TEXT("Global table has 4 deduplicated states"), StateTable.Num(), 4);
	TestEqual(TEXT("First-seen order: Idle == 0"), StateTable.FindStateID(TAG_SMCompileIdle), 0);
	TestEqual(TEXT("First-seen order: Walk == 1"), StateTable.FindStateID(TAG_SMCompileWalk), 1);
	TestEqual(TEXT("First-seen order: Dead == 2"), StateTable.FindStateID(TAG_SMCompileDead), 2);
	TestEqual(TEXT("First-seen order: Attack == 3"), StateTable.FindStateID(TAG_SMCompileAttack), 3);

	TArray<FFluxPrimeCompiledArchetypeStateData> RuntimeCopies;
	TArray<TArray<int32>> SlotToGlobalIds;
	const FFluxPrimeStateMachineCompileResult CompileResult =
		FluxPrimeStateMachineCompile::CompileArchetypeMappings(Archetypes, StateTable, RuntimeCopies, SlotToGlobalIds);

	TestTrue(TEXT("CompileArchetypeMappings succeeds"), CompileResult.bSuccess);
	TestEqual(TEXT("CompileArchetypeMappings emits 0 errors"), CompileResult.Errors.Num(), 0);
	TestEqual(TEXT("One runtime copy per archetype"), RuntimeCopies.Num(), 3);
	TestEqual(TEXT("One slot mapping array per archetype"), SlotToGlobalIds.Num(), 3);

	TestEqual(TEXT("Archetype 0 slot 0 -> Idle (0)"), SlotToGlobalIds[0][0], 0);
	TestEqual(TEXT("Archetype 0 slot 1 -> Walk (1)"), SlotToGlobalIds[0][1], 1);
	TestEqual(TEXT("Archetype 1 slot 0 -> Dead (2)"), SlotToGlobalIds[1][0], 2);
	TestEqual(TEXT("Archetype 1 slot 1 -> Walk (1)"), SlotToGlobalIds[1][1], 1);
	TestEqual(TEXT("Archetype 2 slot 0 -> Attack (3)"), SlotToGlobalIds[2][0], 3);

	// Verify deep copy: mutating runtime copy does not alter authored UFluxPrimeStateConfiguration.
	RuntimeCopies[0].StateData[0].IdentityState = TAG_SMCompileDead;
	RuntimeCopies[0].StateData[0].State.Reset();
	TestEqual(TEXT("Source asset tag untouched after runtime mutation"),
		Config0->StateData[0].IdentityState, FGameplayTag(TAG_SMCompileIdle));
	TestTrue(TEXT("Source asset FInstancedStruct untouched after runtime mutation"),
		Config0->StateData[0].State.IsValid());

	// Verify sparse raw TConstArrayView<FGameplayTag> with holes + custom archetype container template.
	TArray<FGameplayTag> SparseTags;
	SparseTags.SetNum(6);
	SparseTags[2] = TAG_SMCompileIdle;
	SparseTags[5] = TAG_SMCompileWalk;

	const TArray<const UFluxPrimeStateConfiguration*> SingleArchetype = { Config0 };
	TArray<FCustomCompiledArchetypeCopy> CustomCopies;
	TArray<TArray<int32>> SparseSlots;
	const FFluxPrimeStateMachineCompileResult SparseResult =
		FluxPrimeStateMachineCompile::CompileArchetypeMappings(SingleArchetype,
			TConstArrayView<FGameplayTag>(SparseTags), CustomCopies, SparseSlots);

	TestTrue(TEXT("Sparse global view compiles with custom copy container"), SparseResult.bSuccess);
	TestEqual(TEXT("Sparse Idle mapped to global id 2"), SparseSlots[0][0], 2);
	TestEqual(TEXT("Sparse Walk mapped to global id 5"), SparseSlots[0][1], 5);

	// Verify exact int8 boundary: 128 unique states succeed.
	TArray<FFluxPrimeStateDataEditor> BoundaryEntries;
	BoundaryEntries.Reserve(FluxPrimeMaxGlobalStateCount);
	for (int32 Index = 0; Index < FluxPrimeMaxGlobalStateCount; ++Index)
	{
		BoundaryEntries.Add(MakeStateSlot(MakeSyntheticStateTag(Index), false));
	}
	UFluxPrimeStateConfiguration* BoundaryConfig = MakeStateConfig(Outer, BoundaryEntries);
	const TArray<const UFluxPrimeStateConfiguration*> BoundaryArchetypes = { BoundaryConfig };

	FFluxPrimeGlobalStateTable BoundaryTable;
	const FFluxPrimeStateMachineCompileResult BoundaryBuild =
		FluxPrimeStateMachineCompile::BuildGlobalStateTable(BoundaryArchetypes, BoundaryTable);
	TestTrue(TEXT("Exact 128 states pass BuildGlobalStateTable"), BoundaryBuild.bSuccess);
	TestEqual(TEXT("Boundary table holds 128 states"), BoundaryTable.Num(), FluxPrimeMaxGlobalStateCount);

	TArray<FFluxPrimeCompiledArchetypeStateData> BoundaryCopies;
	TArray<TArray<int32>> BoundarySlots;
	const FFluxPrimeStateMachineCompileResult BoundaryCompile =
		FluxPrimeStateMachineCompile::CompileArchetypeMappings(BoundaryArchetypes, BoundaryTable,
			BoundaryCopies, BoundarySlots);
	TestTrue(TEXT("Exact 128 states pass CompileArchetypeMappings"), BoundaryCompile.bSuccess);
	TestEqual(TEXT("Last boundary slot maps to 127"), BoundarySlots[0][FluxPrimeMaxGlobalStateCount - 1], 127);

	// Verify failed re-compile clears pre-populated outputs so no stale copies survive.
	const TArray<const UFluxPrimeStateConfiguration*> BrokenArchetypes = { nullptr };
	const FFluxPrimeStateMachineCompileResult FailedRecompile =
		FluxPrimeStateMachineCompile::CompileArchetypeMappings(BrokenArchetypes, BoundaryTable,
			BoundaryCopies, BoundarySlots);
	TestFalse(TEXT("Failed re-compile reports failure"), FailedRecompile.bSuccess);
	TestEqual(TEXT("Failed re-compile clears OutRuntimeStateData"), BoundaryCopies.Num(), 0);
	TestEqual(TEXT("Failed re-compile clears OutAuthoredSlotToGlobalStateId"), BoundarySlots.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeStateMachineCompileRejectTest,
	"FluxPrime.StateMachine.Compile.RejectOverflowDuplicatesAndMissing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeStateMachineCompileRejectTest::RunTest(const FString& Parameters)
{
	UObject* Outer = GetTransientPackage();

	// 1. BuildGlobalStateTable: empty archetype list.
	{
		FFluxPrimeGlobalStateTable Table;
		Table.RegisterState(TAG_SMCompileIdle);
		const TArray<const UFluxPrimeStateConfiguration*> EmptyArchetypes;
		const FFluxPrimeStateMachineCompileResult Result =
			FluxPrimeStateMachineCompile::BuildGlobalStateTable(EmptyArchetypes, Table);
		TestFalse(TEXT("Empty archetypes rejected by BuildGlobalStateTable"), Result.bSuccess);
		TestTrue(TEXT("Empty archetypes reports an error"), Result.Errors.Num() > 0);
		TestTrue(TEXT("Failed BuildGlobalStateTable resets OutTable"), Table.IsEmpty());
	}

	// 2. BuildGlobalStateTable: null StateIdentity and empty StateData.
	{
		FFluxPrimeGlobalStateTable Table;
		const TArray<const UFluxPrimeStateConfiguration*> NullArchetype = { nullptr };
		const FFluxPrimeStateMachineCompileResult NullResult =
			FluxPrimeStateMachineCompile::BuildGlobalStateTable(NullArchetype, Table);
		TestFalse(TEXT("Null StateIdentity rejected by BuildGlobalStateTable"), NullResult.bSuccess);
		TestTrue(TEXT("Null StateIdentity error mentions StateIdentity"),
			NullResult.Errors.Num() > 0 && NullResult.Errors[0].Field == TEXT("StateIdentity"));

		UFluxPrimeStateConfiguration* EmptyConfig = MakeStateConfig(Outer, {});
		const TArray<const UFluxPrimeStateConfiguration*> EmptyStateData = { EmptyConfig };
		const FFluxPrimeStateMachineCompileResult EmptyResult =
			FluxPrimeStateMachineCompile::BuildGlobalStateTable(EmptyStateData, Table);
		TestFalse(TEXT("Empty StateData rejected by BuildGlobalStateTable"), EmptyResult.bSuccess);
		TestTrue(TEXT("Empty StateData clears OutTable"), Table.IsEmpty());
	}

	// 3. BuildGlobalStateTable: invalid tag inside StateData.
	{
		UFluxPrimeStateConfiguration* InvalidTagConfig = MakeStateConfig(Outer, {
			MakeStateSlot(TAG_SMCompileIdle),
			MakeStateSlot(FGameplayTag())
		});
		FFluxPrimeGlobalStateTable Table;
		const TArray<const UFluxPrimeStateConfiguration*> Archetypes = { InvalidTagConfig };
		const FFluxPrimeStateMachineCompileResult Result =
			FluxPrimeStateMachineCompile::BuildGlobalStateTable(Archetypes, Table);
		TestFalse(TEXT("Invalid state tag rejected by BuildGlobalStateTable"), Result.bSuccess);
		TestTrue(TEXT("OutTable cleared on invalid tag error"), Table.IsEmpty());
	}

	// 4. Overflow (> 128 states) in both BuildGlobalStateTable and CompileArchetypeMappings.
	{
		TArray<FFluxPrimeStateDataEditor> OverflowEntries;
		FFluxPrimeGlobalStateTable OverflowTable;
		const int32 OverflowCount = FluxPrimeMaxGlobalStateCount + 1;
		OverflowEntries.Reserve(OverflowCount);
		for (int32 Index = 0; Index < OverflowCount; ++Index)
		{
			const FGameplayTag Tag = MakeSyntheticStateTag(Index);
			OverflowEntries.Add(MakeStateSlot(Tag, false));
			OverflowTable.RegisterState(Tag);
		}

		UFluxPrimeStateConfiguration* OverflowConfig = MakeStateConfig(Outer, OverflowEntries);
		const TArray<const UFluxPrimeStateConfiguration*> Archetypes = { OverflowConfig };

		FFluxPrimeGlobalStateTable BuiltTable;
		const FFluxPrimeStateMachineCompileResult BuildOverflow =
			FluxPrimeStateMachineCompile::BuildGlobalStateTable(Archetypes, BuiltTable);
		TestFalse(TEXT("129 states rejected by BuildGlobalStateTable"), BuildOverflow.bSuccess);
		TestTrue(TEXT("Overflow message mentions int8 limit"),
			BuildOverflow.Errors.Num() > 0 &&
			BuildOverflow.Errors[0].Message.Contains(TEXT("exceeds the int8 runtime carrier limit")));
		TestTrue(TEXT("Overflow clears BuiltTable"), BuiltTable.IsEmpty());

		TArray<FFluxPrimeCompiledArchetypeStateData> RuntimeCopies;
		TArray<TArray<int32>> SlotIds;
		const FFluxPrimeStateMachineCompileResult CompileOverflow =
			FluxPrimeStateMachineCompile::CompileArchetypeMappings(Archetypes, OverflowTable, RuntimeCopies, SlotIds);
		TestFalse(TEXT("129 states rejected by CompileArchetypeMappings"), CompileOverflow.bSuccess);
		TestEqual(TEXT("Overflow compile leaves empty RuntimeCopies"), RuntimeCopies.Num(), 0);
		TestEqual(TEXT("Overflow compile leaves empty SlotIds"), SlotIds.Num(), 0);
	}

	// 5. CompileArchetypeMappings: empty global state table.
	{
		UFluxPrimeStateConfiguration* Config = MakeStateConfig(Outer, { MakeStateSlot(TAG_SMCompileIdle) });
		const TArray<const UFluxPrimeStateConfiguration*> Archetypes = { Config };
		FFluxPrimeGlobalStateTable EmptyTable;
		TArray<FFluxPrimeCompiledArchetypeStateData> RuntimeCopies;
		TArray<TArray<int32>> SlotIds;
		const FFluxPrimeStateMachineCompileResult Result =
			FluxPrimeStateMachineCompile::CompileArchetypeMappings(Archetypes, EmptyTable, RuntimeCopies, SlotIds);
		TestFalse(TEXT("Empty global table rejected by CompileArchetypeMappings"), Result.bSuccess);
		TestTrue(TEXT("Empty global table reports non-empty requirement"),
			Result.Errors.Num() > 0 && Result.Errors[0].Field == TEXT("GlobalStateTable"));
	}

	// 6. CompileArchetypeMappings: duplicate tag inside GlobalStateTags view.
	{
		UFluxPrimeStateConfiguration* Config = MakeStateConfig(Outer, { MakeStateSlot(TAG_SMCompileIdle) });
		const TArray<const UFluxPrimeStateConfiguration*> Archetypes = { Config };
		const TArray<FGameplayTag> DuplicateGlobalTags = { TAG_SMCompileIdle, TAG_SMCompileWalk, TAG_SMCompileIdle };
		TArray<FFluxPrimeCompiledArchetypeStateData> RuntimeCopies;
		TArray<TArray<int32>> SlotIds;
		const FFluxPrimeStateMachineCompileResult Result =
			FluxPrimeStateMachineCompile::CompileArchetypeMappings(Archetypes,
				TConstArrayView<FGameplayTag>(DuplicateGlobalTags), RuntimeCopies, SlotIds);
		TestFalse(TEXT("Duplicate tag in GlobalStateTags view rejected"), Result.bSuccess);
		TestEqual(TEXT("Duplicate global tag leaves empty outputs"), RuntimeCopies.Num(), 0);
	}

	// 7. CompileArchetypeMappings: unregistered tag and duplicate tag within an archetype.
	{
		FFluxPrimeGlobalStateTable Table;
		Table.RegisterState(TAG_SMCompileIdle);
		Table.RegisterState(TAG_SMCompileWalk);

		UFluxPrimeStateConfiguration* MissingConfig = MakeStateConfig(Outer, { MakeStateSlot(TAG_SMCompileMissing) });
		const TArray<const UFluxPrimeStateConfiguration*> MissingArchetypes = { MissingConfig };
		TArray<FFluxPrimeCompiledArchetypeStateData> RuntimeCopies;
		TArray<TArray<int32>> SlotIds;
		const FFluxPrimeStateMachineCompileResult MissingResult =
			FluxPrimeStateMachineCompile::CompileArchetypeMappings(MissingArchetypes, Table, RuntimeCopies, SlotIds);
		TestFalse(TEXT("Unregistered state tag rejected"), MissingResult.bSuccess);
		TestTrue(TEXT("Unregistered state error names missing tag"),
			MissingResult.Errors.Num() == 1 &&
			MissingResult.Errors[0].Message.Contains(TEXT("is not registered in the global state table")));

		UFluxPrimeStateConfiguration* DuplicateConfig = MakeStateConfig(Outer, {
			MakeStateSlot(TAG_SMCompileIdle),
			MakeStateSlot(TAG_SMCompileIdle)
		});
		const TArray<const UFluxPrimeStateConfiguration*> DuplicateArchetypes = { DuplicateConfig };
		const FFluxPrimeStateMachineCompileResult DupResult =
			FluxPrimeStateMachineCompile::CompileArchetypeMappings(DuplicateArchetypes, Table, RuntimeCopies, SlotIds);
		TestFalse(TEXT("Duplicate state tag per archetype rejected"), DupResult.bSuccess);
		TestTrue(TEXT("Duplicate state error mentions authored more than once"),
			DupResult.Errors.Num() == 1 &&
			DupResult.Errors[0].Message.Contains(TEXT("authored more than once")));
		TestEqual(TEXT("Duplicate rejection clears RuntimeCopies"), RuntimeCopies.Num(), 0);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeTransitionTableAndBaseManagerTest,
	"FluxPrime.StateMachine.Compile.TransitionTableAndBaseManager",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeTransitionTableAndBaseManagerTest::RunTest(const FString& Parameters)
{
	// Part A: FFluxPrimeBaseStateTransition table, view, and legacy callback overloads.
	const FFluxPrimeTransitionConditionExecute AlwaysTrue =
		[](FInstancedStruct&, const int32, const int32, FFluxPrimeArchetypeDataStore&) -> bool
	{
		return true;
	};

	FFluxPrimeGlobalStateTable Table;
	Table.RegisterState(TAG_SMCompileIdle);
	Table.RegisterState(TAG_SMCompileWalk);
	for (int32 Index = 2; Index < FluxPrimeMaxGlobalStateCount; ++Index)
	{
		Table.RegisterState(MakeSyntheticStateTag(Index));
	}
	const FGameplayTag Boundary127Tag = Table.FindStateTag(127);
	const FGameplayTag Overflow128Tag = MakeSyntheticStateTag(128);
	Table.RegisterState(Overflow128Tag); // index 128 (> int8::Max)

	FInstancedStruct DummyA = FInstancedStruct::Make<FFluxPrimeRegistryTestTransition>();
	FInstancedStruct DummyB = FInstancedStruct::Make<FFluxPrimeRegistryTestTransition>();
	FTestableTableStateTransition Transition;

	AddExpectedError(TEXT("outside valid int8 range"), EAutomationExpectedErrorFlags::Contains, 2);
	TestEqual(TEXT("Table overload rejects missing target tag"),
		Transition.RegisterWithTable(AlwaysTrue, Table, DummyA, TAG_SMCompileIdle, TAG_SMCompileMissing),
		INDEX_NONE);
	TestEqual(TEXT("View overload rejects index 128 (> int8::Max)"),
		Transition.RegisterWithView(AlwaysTrue, Table.View(), DummyA, TAG_SMCompileIdle, Overflow128Tag),
		INDEX_NONE);

	TestTrue(TEXT("Table overload registers Idle (0) -> Walk (1)"),
		Transition.RegisterWithTable(AlwaysTrue, Table, DummyA, TAG_SMCompileIdle, TAG_SMCompileWalk) != INDEX_NONE);
	TestTrue(TEXT("View overload registers Walk (1) -> Boundary127 (127)"),
		Transition.RegisterWithView(AlwaysTrue, Table.View(), DummyB, TAG_SMCompileWalk, Boundary127Tag) != INDEX_NONE);

	FFluxPrimeArchetypeDataStore Store;
	int8 CurrentState = 0;
	Transition.ExecuteStateTransition(CurrentState, 0, 0, Store);
	TestEqual(TEXT("First tick transitions 0 -> 1 without cascading"), CurrentState, int8(1));
	Transition.ExecuteStateTransition(CurrentState, 0, 0, Store);
	TestEqual(TEXT("Second tick transitions 1 -> 127"), CurrentState, int8(127));

	// Legacy FGetStateID overload remains operational.
	FTestableTableStateTransition LegacyTransition;
	const FGetStateID LegacyCallback = [&Table](FGameplayTag Tag) -> int32
	{
		return Table.FindStateID(Tag);
	};
	TestTrue(TEXT("Legacy FGetStateID overload remains functional"),
		LegacyTransition.RegisterWithLegacyCallback(AlwaysTrue, LegacyCallback, DummyA,
			TAG_SMCompileIdle, TAG_SMCompileWalk) != INDEX_NONE);
	int8 LegacyState = 0;
	LegacyTransition.ExecuteStateTransition(LegacyState, 0, 0, Store);
	TestEqual(TEXT("Legacy transition moves 0 -> 1"), LegacyState, int8(1));

	// Part B: UFluxPrimeBaseManager StateTable, NotifyTags, DataStores accessors, and IsExecutingModules guard.
	UFluxPrimePauseTestManager* Manager = NewObject<UFluxPrimePauseTestManager>(GetTransientPackage());
	TestTrue(TEXT("Manager starts with empty StateTable"), Manager->GetStateTable().IsEmpty());
	TestEqual(TEXT("Manager starts with empty NotifyTags"), Manager->GetNotifyTags().Num(), 0);
	TestFalse(TEXT("IsExecutingModules defaults to false"), Manager->IsExecutingModules());

	FBaseManagerProtectedBridge::RegisterState(*Manager, FGameplayTag());
	TestEqual(TEXT("Invalid tag ignored by RegisterStateID"), FBaseManagerProtectedBridge::GetCount(*Manager), 0);

	FBaseManagerProtectedBridge::RegisterState(*Manager, TAG_SMCompileIdle);
	FBaseManagerProtectedBridge::RegisterState(*Manager, TAG_SMCompileWalk);
	FBaseManagerProtectedBridge::RegisterState(*Manager, TAG_SMCompileIdle);
	TestEqual(TEXT("GetStateCount reflects deduplicated StateTable"), FBaseManagerProtectedBridge::GetCount(*Manager), 2);
	TestEqual(TEXT("GetStateID delegates to StateTable"), FBaseManagerProtectedBridge::GetState(*Manager, TAG_SMCompileWalk), 1);
	TestEqual(TEXT("GetStateTable().FindStateID matches protected GetStateID"),
		Manager->GetStateTable().FindStateID(TAG_SMCompileWalk), 1);

	TestEqual(TEXT("RegisterNotifyTag rejects invalid tag"),
		FBaseManagerProtectedBridge::RegisterNotify(*Manager, FGameplayTag()), INDEX_NONE);
	TestEqual(TEXT("RegisterNotifyTag assigns 0 to NotifyA"),
		FBaseManagerProtectedBridge::RegisterNotify(*Manager, TAG_SMCompileNotifyA), 0);
	TestEqual(TEXT("RegisterNotifyTag deduplicates NotifyA"),
		FBaseManagerProtectedBridge::RegisterNotify(*Manager, TAG_SMCompileNotifyA), 0);
	TestEqual(TEXT("RegisterNotifyTag assigns 1 to NotifyB"),
		FBaseManagerProtectedBridge::RegisterNotify(*Manager, TAG_SMCompileNotifyB), 1);
	TestEqual(TEXT("FindNotifyTagID resolves NotifyB"),
		FBaseManagerProtectedBridge::FindNotify(*Manager, TAG_SMCompileNotifyB), 1);
	TestEqual(TEXT("GetNotifyTags exposes registered tags"), Manager->GetNotifyTags().Num(), 2);

	Manager->GetMutableDataStores().SetNum(2);
	TestEqual(TEXT("GetDataStores reflects GetMutableDataStores mutations"), Manager->GetDataStores().Num(), 2);

	FInstancedStruct ModuleStorage = FInstancedStruct::Make<FFluxPrimePauseCounterModule>();
	GObservedExecutingManager = Manager;
	GObservedIsExecutingInsideModule = false;
	GObservedExecuteCalls = 0;

	Manager->InstallCounter(ModuleStorage, &ObserveExecutingModule);
	TestFalse(TEXT("IsExecutingModules is false before Dispatch"), Manager->IsExecutingModules());
	Manager->Dispatch();
	TestEqual(TEXT("Module executed once"), GObservedExecuteCalls, 1);
	TestTrue(TEXT("IsExecutingModules observed true inside ExecuteModules"), GObservedIsExecutingInsideModule);
	TestFalse(TEXT("IsExecutingModules restored to false after ExecuteModules"), Manager->IsExecutingModules());
	GObservedExecutingManager = nullptr;

	FBaseManagerProtectedBridge::ResetStates(*Manager);
	FBaseManagerProtectedBridge::ResetNotifies(*Manager);
	TestTrue(TEXT("ResetStateTable clears StateTable"), Manager->GetStateTable().IsEmpty());
	TestEqual(TEXT("ResetNotifyTags clears NotifyTags"), Manager->GetNotifyTags().Num(), 0);

	return true;
}
#endif
