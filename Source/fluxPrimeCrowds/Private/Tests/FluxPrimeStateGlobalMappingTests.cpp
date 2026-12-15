#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Data/FluxPrimeCrowdsIdentity.h"
#include "Modules/FluxPrimeCrowdsSystemsModule.h"
#include "Systems/State/FluxPrimeCrowdsStateMachineSystem.h"
#include "Systems/State/FluxPrimeCrowdsStateTransition.h"
#include "Systems/State/StateLogics/FluxPrimeCrowdsDeadState.h"
#include "Systems/State/StateLogics/FluxPrimeCrowdsIdleState.h"
#include "Systems/State/StateLogics/FluxPrimeCrowdsWalkState.h"
#include "Systems/State/TransitionLogics/FluxPrimeCrowdsDeadTransition.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "NativeGameplayTags.h"
#include "UObject/UnrealType.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingIdle, "FluxPrime.Tests.StateMapping.Idle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingWalk, "FluxPrime.Tests.StateMapping.Walk");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingDead, "FluxPrime.Tests.StateMapping.Dead");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingUnknown, "FluxPrime.Tests.StateMapping.Unknown");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingEntityState, "FluxPrime.Tests.StateMapping.EntityState");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingHealth, "FluxPrime.Tests.StateMapping.Health");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingLocation, "FluxPrime.Tests.StateMapping.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingBackToPool, "FluxPrime.Tests.StateMapping.BackToPool");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingRequestNotify, "FluxPrime.Tests.StateMapping.RequestNotify");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingRequestAbility, "FluxPrime.Tests.StateMapping.RequestAbility");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingNotifyAbility, "FluxPrime.Tests.StateMapping.NotifyAbility");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingNotifyDead, "FluxPrime.Tests.StateMapping.NotifyDead");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingNotifySFX, "FluxPrime.Tests.StateMapping.NotifySFX");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingNotifyVFX, "FluxPrime.Tests.StateMapping.NotifyVFX");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingNotifyUnknown, "FluxPrime.Tests.StateMapping.NotifyUnknown");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingAnimId, "FluxPrime.Tests.StateMapping.AnimId");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingAnimState, "FluxPrime.Tests.StateMapping.AnimState");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingAnimTime, "FluxPrime.Tests.StateMapping.AnimTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingAnimFrame, "FluxPrime.Tests.StateMapping.AnimFrame");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateMappingAnimCell, "FluxPrime.Tests.StateMapping.AnimCell");

namespace
{
FFluxPrimeStateDataEditor MakeEntry(FGameplayTag StateTag, bool bIdle)
{
	FFluxPrimeStateDataEditor Entry;
	Entry.IdentityState = StateTag;
	if (bIdle) Entry.State.InitializeAs<FFluxPrimeCrowdsIdleState>();
	else Entry.State.InitializeAs<FFluxPrimeCrowdsWalkState>();
	return Entry;
}

UFluxPrimeStateConfiguration* MakeStateIdentity(UObject* Outer, const TArray<FFluxPrimeStateDataEditor>& Entries)
{
	UFluxPrimeStateConfiguration* Identity = NewObject<UFluxPrimeStateConfiguration>(Outer);
	Identity->StateData = Entries;
	return Identity;
}

UFluxPrimeCrowdsIdentity* MakeCrowdIdentity(UObject* Outer, FName Name, UFluxPrimeStateConfiguration* StateIdentity)
{
	UFluxPrimeCrowdsIdentity* Identity = NewObject<UFluxPrimeCrowdsIdentity>(Outer);
	Identity->Identity = Name;
	Identity->StateIdentity = StateIdentity;
	return Identity;
}

void FillStore(FFluxPrimeArchetypeDataStore& Store)
{
	Store.SetTotalEntityCount(1);
	Store.SetActiveEntityCount(1);
	Store.AddBuffer(TAG_StateMappingEntityState, FFluxPrimeWrapperInt8::StaticStruct(),
		sizeof(FFluxPrimeWrapperInt8), 1);
}

void SetNotifyTag(FFluxPrimeNotifyBase& Notify, FGameplayTag Tag)
{
	*FindFProperty<FStructProperty>(FFluxPrimeNotifyBase::StaticStruct(), TEXT("NotifyTag"))
		->ContainerPtrToValuePtr<FGameplayTag>(&Notify) = Tag;
}

FFluxPrimeCrowdsStateMachineSystemContext MakeContext(TArray<FFluxPrimeArchetypeEntityCatalog>& Catalog,
	TArray<FFluxPrimeArchetypeDataStore>& Stores, int32 GlobalStateCount, FGetStateID GetStateID)
{
	FFluxPrimeCrowdsStateMachineSystemContext Context;
	Context.getStateID = MoveTemp(GetStateID);
	Context.globalStateCount = GlobalStateCount;
	Context.entityCatalog = &Catalog;
	Context.dataStores = &Stores;
	return Context;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeStateGlobalMappingTest, "FluxPrime.Critical.StateGlobalMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeStateGlobalMappingTest::RunTest(const FString& Parameters)
{
	UObject* Outer = GetTransientPackage();

	const FGetStateID DenseLookup = [](FGameplayTag Tag)
	{
		if (Tag == TAG_StateMappingIdle) return 0;
		if (Tag == TAG_StateMappingWalk) return 1;
		return static_cast<int32>(INDEX_NONE);
	};

	// The same two states are authored in opposite asset order.
	UFluxPrimeStateConfiguration* StateA = MakeStateIdentity(Outer, {
		MakeEntry(TAG_StateMappingIdle, true), MakeEntry(TAG_StateMappingWalk, false) });
	UFluxPrimeStateConfiguration* StateB = MakeStateIdentity(Outer, {
		MakeEntry(TAG_StateMappingWalk, false), MakeEntry(TAG_StateMappingIdle, true) });

	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	FFluxPrimeArchetypeEntityCatalog EntryA;
	EntryA.EntityIdentity = MakeCrowdIdentity(Outer, TEXT("A"), StateA);
	EntryA.TotalEntityOnPool = 1;
	Catalog.Add(EntryA);
	FFluxPrimeArchetypeEntityCatalog EntryB;
	EntryB.EntityIdentity = MakeCrowdIdentity(Outer, TEXT("B"), StateB);
	EntryB.TotalEntityOnPool = 1;
	Catalog.Add(EntryB);

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(2);
	FillStore(Stores[0]);
	FillStore(Stores[1]);

	FFluxPrimeCrowdsStateMachineSystem System;
	System.DataTagConfig.EntityDataStateConfig.EntityDataTag = TAG_StateMappingEntityState;
	System.DataTagConfig.EntityDataStateConfig.ExpectedStructType = FFluxPrimeWrapperInt8::StaticStruct();
	System.Initialized(MakeContext(Catalog, Stores, 2, DenseLookup));

	TestTrue(TEXT("Reordered state assets initialize"), System.IsAllDataValid);
	TestEqual(TEXT("One mapping per archetype"), System.GetRuntimeDataStateMachine().Num(), 2);
	TestEqual(TEXT("Executor arrays use the global state count"), System.GetRuntimeDataStateMachine()[0].State.Num(), 2);
	TestEqual(TEXT("Transition arrays use the global state count"), System.GetRuntimeDataStateMachine()[0].Transition.Num(), 2);

	const auto& StateArrayA = System.GetRuntimeDataStateMachine()[0].State;
	const auto& StateArrayB = System.GetRuntimeDataStateMachine()[1].State;
	TestTrue(TEXT("A stores Idle at global id 0"),
		StateArrayA[0].Data && StateArrayA[0].Data->GetScriptStruct() == FFluxPrimeCrowdsIdleState::StaticStruct());
	TestTrue(TEXT("A stores Walk at global id 1"),
		StateArrayA[1].Data && StateArrayA[1].Data->GetScriptStruct() == FFluxPrimeCrowdsWalkState::StaticStruct());
	TestTrue(TEXT("B stores Walk at global id 1 despite reversed asset order"),
		StateArrayB[1].Data && StateArrayB[1].Data->GetScriptStruct() == FFluxPrimeCrowdsWalkState::StaticStruct());
	TestTrue(TEXT("B stores Idle at global id 0 despite reversed asset order"),
		StateArrayB[0].Data && StateArrayB[0].Data->GetScriptStruct() == FFluxPrimeCrowdsIdleState::StaticStruct());
	TestTrue(TEXT("Every registered executor has a dispatch thunk"), StateArrayA[0].Execute != nullptr);

	System.Initialized(MakeContext(Catalog, Stores, 2, DenseLookup));
	TestEqual(TEXT("Repeated initialization does not append executors"),
		System.GetRuntimeDataStateMachine()[0].State.Num(), 2);

	// A sparse global table leaves explicit holes instead of dense shifting.
	UFluxPrimeStateConfiguration* StateC = MakeStateIdentity(Outer, { MakeEntry(TAG_StateMappingIdle, true) });
	TArray<FFluxPrimeArchetypeEntityCatalog> SparseCatalog;
	FFluxPrimeArchetypeEntityCatalog EntryC;
	EntryC.EntityIdentity = MakeCrowdIdentity(Outer, TEXT("C"), StateC);
	EntryC.TotalEntityOnPool = 1;
	SparseCatalog.Add(EntryC);

	TArray<FFluxPrimeArchetypeDataStore> SparseStores;
	SparseStores.SetNum(1);
	FillStore(SparseStores[0]);

	const FGetStateID SparseLookup = [](FGameplayTag Tag)
	{
		if (Tag == TAG_StateMappingIdle) return 2;
		if (Tag == TAG_StateMappingWalk) return 5;
		return static_cast<int32>(INDEX_NONE);
	};

	FFluxPrimeCrowdsStateMachineSystem SparseSystem;
	SparseSystem.DataTagConfig = System.DataTagConfig;
	SparseSystem.Initialized(MakeContext(SparseCatalog, SparseStores, 6, SparseLookup));

	TestTrue(TEXT("Sparse state ids initialize"), SparseSystem.IsAllDataValid);
	const auto& SparseStates = SparseSystem.GetRuntimeDataStateMachine()[0].State;
	TestEqual(TEXT("Sparse arrays are sized to the global table"), SparseStates.Num(), 6);
	TestTrue(TEXT("Sparse Idle lands at global id 2"),
		SparseStates[2].Data && SparseStates[2].Data->GetScriptStruct() == FFluxPrimeCrowdsIdleState::StaticStruct());
	TestNull(TEXT("Global id 0 is an explicit hole"), SparseStates[0].Execute);
	TestNull(TEXT("Global id 5 is an explicit hole"), SparseStates[5].Execute);

	// A state that is not in the global table is a named initialization failure.
	UFluxPrimeStateConfiguration* StateMissing = MakeStateIdentity(Outer, { MakeEntry(TAG_StateMappingUnknown, true) });
	TArray<FFluxPrimeArchetypeEntityCatalog> MissingCatalog;
	FFluxPrimeArchetypeEntityCatalog EntryMissing;
	EntryMissing.EntityIdentity = MakeCrowdIdentity(Outer, TEXT("Missing"), StateMissing);
	EntryMissing.TotalEntityOnPool = 1;
	MissingCatalog.Add(EntryMissing);

	FFluxPrimeCrowdsStateMachineSystem MissingSystem;
	MissingSystem.DataTagConfig = System.DataTagConfig;
	AddExpectedError(TEXT("is not registered in the global state table"), EAutomationExpectedErrorFlags::Contains, 1);
	MissingSystem.Initialized(MakeContext(MissingCatalog, SparseStores, 6, SparseLookup));
	TestFalse(TEXT("An unregistered state tag invalidates the state machine"), MissingSystem.IsAllDataValid);
	TestEqual(TEXT("Failed initialization leaves no executor table"), MissingSystem.GetRuntimeDataStateMachine().Num(), 0);

	// Authoring the same state tag twice would silently overwrite one executor; it is rejected instead.
	UFluxPrimeStateConfiguration* StateDuplicate = MakeStateIdentity(Outer, {
		MakeEntry(TAG_StateMappingIdle, true), MakeEntry(TAG_StateMappingIdle, false) });
	TArray<FFluxPrimeArchetypeEntityCatalog> DuplicateCatalog;
	FFluxPrimeArchetypeEntityCatalog EntryDuplicate;
	EntryDuplicate.EntityIdentity = MakeCrowdIdentity(Outer, TEXT("Duplicate"), StateDuplicate);
	EntryDuplicate.TotalEntityOnPool = 1;
	DuplicateCatalog.Add(EntryDuplicate);

	FFluxPrimeCrowdsStateMachineSystem DuplicateSystem;
	DuplicateSystem.DataTagConfig = System.DataTagConfig;
	AddExpectedError(TEXT("authored more than once"), EAutomationExpectedErrorFlags::Contains, 1);
	DuplicateSystem.Initialized(MakeContext(DuplicateCatalog, SparseStores, 6, SparseLookup));
	TestFalse(TEXT("A duplicate state tag invalidates the state machine"), DuplicateSystem.IsAllDataValid);

	// State ids live in int8 carriers, so a wider global table cannot be addressed safely.
	FFluxPrimeCrowdsStateMachineSystem LimitSystem;
	LimitSystem.DataTagConfig = System.DataTagConfig;
	AddExpectedError(TEXT("exceeds the int8 runtime carrier limit"), EAutomationExpectedErrorFlags::Contains, 1);
	LimitSystem.Initialized(MakeContext(SparseCatalog, SparseStores, FluxPrimeMaxGlobalStateCount + 1, SparseLookup));
	TestFalse(TEXT("A global table above the int8 limit is rejected"), LimitSystem.IsAllDataValid);

	// A failed rebuild must not leave executor pointers into the destroyed runtime copies.
	FFluxPrimeCrowdsStateMachineSystem ReinitSystem;
	ReinitSystem.DataTagConfig = System.DataTagConfig;
	ReinitSystem.Initialized(MakeContext(Catalog, Stores, 2, DenseLookup));
	TestEqual(TEXT("Reinit baseline registers executors"), ReinitSystem.GetRuntimeDataStateMachine().Num(), 2);

	TArray<FFluxPrimeArchetypeEntityCatalog> BrokenCatalog;
	FFluxPrimeArchetypeEntityCatalog EntryBroken;
	BrokenCatalog.Add(EntryBroken);

	AddExpectedError(TEXT("has no StateIdentity"), EAutomationExpectedErrorFlags::Contains, 1);
	ReinitSystem.Initialized(MakeContext(BrokenCatalog, Stores, 2, DenseLookup));
	TestFalse(TEXT("A broken catalog invalidates the state machine"), ReinitSystem.IsAllDataValid);
	TestEqual(TEXT("A failed rebuild drops stale executor tables"),
		ReinitSystem.GetRuntimeDataStateMachine().Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsStateMachineTableMappingTest,
	"FluxPrime.Crowds.StateMachine.TableMappingAndTransitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsStateMachineTableMappingTest::RunTest(const FString& Parameters)
{
	UObject* Outer = GetTransientPackage();

	FFluxPrimeGlobalStateTable StateTable;
	TestEqual(TEXT("Idle registered at 0"), StateTable.RegisterState(TAG_StateMappingIdle), 0);
	TestEqual(TEXT("Walk registered at 1"), StateTable.RegisterState(TAG_StateMappingWalk), 1);
	TestEqual(TEXT("Dead registered at 2"), StateTable.RegisterState(TAG_StateMappingDead), 2);

	// Author Walk -> Dead transition using FFluxPrimeCrowdsDeadTransition inside FFluxPrimeCrowdsStateTransition.
	FFluxPrimeStateDataEditor WalkWithTransition = MakeEntry(TAG_StateMappingWalk, false);
	WalkWithTransition.Transition.InitializeAs<FFluxPrimeCrowdsStateTransition>();
	{
		FFluxPrimeCrowdsStateTransition& Wrapper =
			WalkWithTransition.Transition.GetMutable<FFluxPrimeCrowdsStateTransition>();
		FFluxPrimeTransitionFragment& Fragment = Wrapper.AddTransitionFragment();
		Fragment.FromStateTag = TAG_StateMappingWalk;
		Fragment.ToStateTag = TAG_StateMappingDead;
		Fragment.TransitionFragment.InitializeAs<FFluxPrimeCrowdsDeadTransition>();

		FFluxPrimeCrowdsDeadTransition& DeadCond =
			Fragment.TransitionFragment.GetMutable<FFluxPrimeCrowdsDeadTransition>();
		FStructProperty* ConfigProp =
			FindFProperty<FStructProperty>(FFluxPrimeCrowdsDeadTransition::StaticStruct(), TEXT("DataTagConfig"));
		if (!TestNotNull(TEXT("DeadTransition DataTagConfig property"), ConfigProp)) return false;
		FDeadTransitionDataTagConfig& DeadConfig =
			*ConfigProp->ContainerPtrToValuePtr<FDeadTransitionDataTagConfig>(&DeadCond);
		DeadConfig.EntityDataHealthConfig.EntityDataTag = TAG_StateMappingHealth;
		DeadConfig.EntityDataHealthConfig.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();
	}

	FFluxPrimeStateDataEditor DeadEntry;
	DeadEntry.IdentityState = TAG_StateMappingDead;
	DeadEntry.State.InitializeAs<FFluxPrimeCrowdsIdleState>();

	UFluxPrimeStateConfiguration* StateA = MakeStateIdentity(Outer, {
		MakeEntry(TAG_StateMappingIdle, true), WalkWithTransition, DeadEntry });
	UFluxPrimeStateConfiguration* StateB = MakeStateIdentity(Outer, {
		DeadEntry, WalkWithTransition, MakeEntry(TAG_StateMappingIdle, true) });

	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	{
		FFluxPrimeArchetypeEntityCatalog EntryA;
		EntryA.EntityIdentity = MakeCrowdIdentity(Outer, TEXT("TableA"), StateA);
		EntryA.TotalEntityOnPool = 2;
		Catalog.Add(EntryA);
		FFluxPrimeArchetypeEntityCatalog EntryB;
		EntryB.EntityIdentity = MakeCrowdIdentity(Outer, TEXT("TableB"), StateB);
		EntryB.TotalEntityOnPool = 2;
		Catalog.Add(EntryB);
	}

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(2);
	for (FFluxPrimeArchetypeDataStore& Store : Stores)
	{
		Store.SetTotalEntityCount(2);
		Store.SetActiveEntityCount(2);
		Store.AddBuffer(TAG_StateMappingEntityState, FFluxPrimeWrapperInt8::StaticStruct(),
			sizeof(FFluxPrimeWrapperInt8), 2);
		Store.AddBuffer(TAG_StateMappingHealth, FFluxPrimeWrapperInt16::StaticStruct(),
			sizeof(FFluxPrimeWrapperInt16), 2);
	}

	// Table-based initialization with getStateID == nullptr and globalStateCount == 0 (inferred from view).
	FFluxPrimeCrowdsStateMachineSystem System;
	System.DataTagConfig.EntityDataStateConfig.EntityDataTag = TAG_StateMappingEntityState;
	System.DataTagConfig.EntityDataStateConfig.ExpectedStructType = FFluxPrimeWrapperInt8::StaticStruct();

	FFluxPrimeCrowdsStateMachineSystemContext TableContext;
	TableContext.GlobalStateTags = StateTable.View();
	TableContext.entityCatalog = &Catalog;
	TableContext.dataStores = &Stores;
	System.Initialized(TableContext);

	TestTrue(TEXT("Table-based state machine initializes with null getStateID"), System.IsAllDataValid);
	TestEqual(TEXT("Table-based mapping count matches catalog"), System.GetRuntimeDataStateMachine().Num(), 2);
	TestEqual(TEXT("State executor array sized from GlobalStateTags.Num()"),
		System.GetRuntimeDataStateMachine()[0].State.Num(), 3);
	TestTrue(TEXT("Archetype B maps Idle to global id 0 despite reversed asset order"),
		System.GetRuntimeDataStateMachine()[1].State[0].Data &&
		System.GetRuntimeDataStateMachine()[1].State[0].Data->GetScriptStruct() == FFluxPrimeCrowdsIdleState::StaticStruct());
	TestTrue(TEXT("Archetype B maps Walk to global id 1"),
		System.GetRuntimeDataStateMachine()[1].State[1].Data &&
		System.GetRuntimeDataStateMachine()[1].State[1].Data->GetScriptStruct() == FFluxPrimeCrowdsWalkState::StaticStruct());
	TestTrue(TEXT("Walk transition wrapper registered at global id 1"),
		System.GetRuntimeDataStateMachine()[0].Transition[1].Execute != nullptr);

	// Verify runtime transition execution initialized strictly via GlobalStateTags (zero lambdas).
	auto* StateBuf = reinterpret_cast<FFluxPrimeWrapperInt8*>(
		Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_StateMappingEntityState)));
	auto* HealthBuf = reinterpret_cast<FFluxPrimeWrapperInt16*>(
		Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_StateMappingHealth)));
	StateBuf[0].ValueInt8 = 1; // Walk
	HealthBuf[0].ValueInt16 = 50; // Alive -> stays Walk
	StateBuf[1].ValueInt8 = 1; // Walk
	HealthBuf[1].ValueInt16 = 0; // Dead -> transitions to Dead (2)

	System.ExecuteSystem(0.016f, Stores);
	TestEqual(TEXT("Healthy entity remains in Walk (1)"), StateBuf[0].ValueInt8, static_cast<int8>(1));
	TestEqual(TEXT("Zero-health entity transitions from Walk (1) to Dead (2) via GlobalStateTags"),
		StateBuf[1].ValueInt8, static_cast<int8>(2));

	// Sparse GlobalStateTags view with invalid placeholder holes.
	TArray<FGameplayTag> SparseTags;
	SparseTags.SetNum(6);
	SparseTags[2] = TAG_StateMappingIdle;
	SparseTags[5] = TAG_StateMappingWalk;

	UFluxPrimeStateConfiguration* SparseStateConfig = MakeStateIdentity(Outer, { MakeEntry(TAG_StateMappingIdle, true) });
	TArray<FFluxPrimeArchetypeEntityCatalog> SparseCatalog;
	FFluxPrimeArchetypeEntityCatalog SparseEntry;
	SparseEntry.EntityIdentity = MakeCrowdIdentity(Outer, TEXT("SparseTable"), SparseStateConfig);
	SparseEntry.TotalEntityOnPool = 1;
	SparseCatalog.Add(SparseEntry);

	TArray<FFluxPrimeArchetypeDataStore> SparseStores;
	SparseStores.SetNum(1);
	FillStore(SparseStores[0]);

	FFluxPrimeCrowdsStateMachineSystem SparseSystem;
	SparseSystem.DataTagConfig = System.DataTagConfig;
	FFluxPrimeCrowdsStateMachineSystemContext SparseContext;
	SparseContext.GlobalStateTags = SparseTags;
	SparseContext.entityCatalog = &SparseCatalog;
	SparseContext.dataStores = &SparseStores;
	SparseSystem.Initialized(SparseContext);

	TestTrue(TEXT("Sparse GlobalStateTags view initializes"), SparseSystem.IsAllDataValid);
	TestEqual(TEXT("Sparse executor table matches view length"),
		SparseSystem.GetRuntimeDataStateMachine()[0].State.Num(), 6);
	TestTrue(TEXT("Sparse Idle lands at id 2"),
		SparseSystem.GetRuntimeDataStateMachine()[0].State[2].Execute != nullptr);
	TestNull(TEXT("Sparse hole at id 0 remains null"), SparseSystem.GetRuntimeDataStateMachine()[0].State[0].Execute);

	// Rejection cases on table path.
	{
		UFluxPrimeStateConfiguration* UnknownState = MakeStateIdentity(Outer, { MakeEntry(TAG_StateMappingUnknown, true) });
		TArray<FFluxPrimeArchetypeEntityCatalog> UnknownCatalog;
		FFluxPrimeArchetypeEntityCatalog Entry;
		Entry.EntityIdentity = MakeCrowdIdentity(Outer, TEXT("UnknownTable"), UnknownState);
		Entry.TotalEntityOnPool = 1;
		UnknownCatalog.Add(Entry);

		FFluxPrimeCrowdsStateMachineSystem UnknownSystem;
		UnknownSystem.DataTagConfig = System.DataTagConfig;
		FFluxPrimeCrowdsStateMachineSystemContext UnknownContext;
		UnknownContext.GlobalStateTags = StateTable.View();
		UnknownContext.entityCatalog = &UnknownCatalog;
		UnknownContext.dataStores = &SparseStores;
		AddExpectedError(TEXT("is not registered in the global state table"), EAutomationExpectedErrorFlags::Contains, 1);
		UnknownSystem.Initialized(UnknownContext);
		TestFalse(TEXT("Unregistered state tag rejected on table path"), UnknownSystem.IsAllDataValid);
		TestEqual(TEXT("Rejected table init drops executor tables"), UnknownSystem.GetRuntimeDataStateMachine().Num(), 0);
	}
	{
		UFluxPrimeStateConfiguration* DupState = MakeStateIdentity(Outer, {
			MakeEntry(TAG_StateMappingIdle, true), MakeEntry(TAG_StateMappingIdle, false) });
		TArray<FFluxPrimeArchetypeEntityCatalog> DupCatalog;
		FFluxPrimeArchetypeEntityCatalog Entry;
		Entry.EntityIdentity = MakeCrowdIdentity(Outer, TEXT("DupTable"), DupState);
		Entry.TotalEntityOnPool = 1;
		DupCatalog.Add(Entry);

		FFluxPrimeCrowdsStateMachineSystem DupSystem;
		DupSystem.DataTagConfig = System.DataTagConfig;
		FFluxPrimeCrowdsStateMachineSystemContext DupContext;
		DupContext.GlobalStateTags = StateTable.View();
		DupContext.entityCatalog = &DupCatalog;
		DupContext.dataStores = &SparseStores;
		AddExpectedError(TEXT("authored more than once"), EAutomationExpectedErrorFlags::Contains, 1);
		DupSystem.Initialized(DupContext);
		TestFalse(TEXT("Duplicate state tag rejected on table path"), DupSystem.IsAllDataValid);
	}
	{
		TArray<FGameplayTag> OversizedTags;
		OversizedTags.SetNum(FluxPrimeMaxGlobalStateCount + 1);
		OversizedTags[0] = TAG_StateMappingIdle;

		FFluxPrimeCrowdsStateMachineSystem LimitSystem;
		LimitSystem.DataTagConfig = System.DataTagConfig;
		FFluxPrimeCrowdsStateMachineSystemContext LimitContext;
		LimitContext.GlobalStateTags = OversizedTags;
		LimitContext.entityCatalog = &SparseCatalog;
		LimitContext.dataStores = &SparseStores;
		AddExpectedError(TEXT("exceeds the int8 runtime carrier limit"), EAutomationExpectedErrorFlags::Contains, 1);
		LimitSystem.Initialized(LimitContext);
		TestFalse(TEXT("Oversized GlobalStateTags (> 128) rejected"), LimitSystem.IsAllDataValid);
	}
	{
		FFluxPrimeCrowdsStateMachineSystem EmptySystem;
		EmptySystem.DataTagConfig = System.DataTagConfig;
		FFluxPrimeCrowdsStateMachineSystemContext EmptyContext;
		EmptyContext.entityCatalog = &SparseCatalog;
		EmptyContext.dataStores = &SparseStores;
		AddExpectedError(TEXT("the global state table is empty"), EAutomationExpectedErrorFlags::Contains, 1);
		EmptySystem.Initialized(EmptyContext);
		TestFalse(TEXT("Empty GlobalStateTags and null getStateID fails gracefully"), EmptySystem.IsAllDataValid);
	}

	// Direct FFluxPrimeCrowdsStateTransition empty-both graceful behavior (zero crash).
	{
		FFluxPrimeCrowdsStateTransition DirectWrapper;
		FFluxPrimeTransitionFragment& Fragment = DirectWrapper.AddTransitionFragment();
		Fragment.FromStateTag = TAG_StateMappingWalk;
		Fragment.ToStateTag = TAG_StateMappingDead;
		Fragment.TransitionFragment.InitializeAs<FFluxPrimeCrowdsDeadTransition>();

		FFluxPrimeCrowdsStateTransitionContext EmptyWrapperContext;
		EmptyWrapperContext.dataStores = &Stores;
		DirectWrapper.Initialized(EmptyWrapperContext);
		int8 StateValue = 1;
		DirectWrapper.ExecuteStateTransition(StateValue, 0, 1, Stores[0]);
		TestEqual(TEXT("Empty transition wrapper lookup registers no transitions"), StateValue, static_cast<int8>(1));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsSystemsModuleTableAndTelemetryTest,
	"FluxPrime.Crowds.SystemsModule.TablePropagationAndNotifies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsSystemsModuleTableAndTelemetryTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world created"), World)) return false;

	UObject* Outer = GetTransientPackage();
	FFluxPrimeGlobalStateTable StateTable;
	StateTable.RegisterState(TAG_StateMappingIdle); // 0
	StateTable.RegisterState(TAG_StateMappingWalk); // 1

	FFluxPrimeGlobalNotifyTable NotifyTable;
	NotifyTable.RegisterNotify(TAG_StateMappingNotifyAbility); // 0
	NotifyTable.RegisterNotify(TAG_StateMappingNotifyDead);    // 1
	NotifyTable.RegisterNotify(TAG_StateMappingNotifySFX);     // 2
	NotifyTable.RegisterNotify(TAG_StateMappingNotifyVFX);     // 3

	UFluxPrimeStateConfiguration* StateConfig = MakeStateIdentity(Outer, {
		MakeEntry(TAG_StateMappingIdle, true), MakeEntry(TAG_StateMappingWalk, false) });
	UFluxPrimeCrowdsIdentity* Identity = MakeCrowdIdentity(Outer, TEXT("TableModuleCrowd"), StateConfig);

	UFluxPrimeAnimationData* AnimData = NewObject<UFluxPrimeAnimationData>(Outer);
	AnimData->DataAnimations.SetNum(2);
	AnimData->DataAnimations[0].StateTag = TAG_StateMappingIdle;
	AnimData->DataAnimations[0].AnimationStartFrame = 0;
	AnimData->DataAnimations[0].AnimationEndFrame = 20;
	{
		FFluxPrimeAnimationNotify& Notify = AnimData->DataAnimations[0].Notifies.AddDefaulted_GetRef();
		Notify.AnimationNotifyTag = TAG_StateMappingNotifyAbility;
		Notify.AnimationNotifyFrame = 10;
	}
	AnimData->DataAnimations[1].StateTag = TAG_StateMappingWalk;
	AnimData->DataAnimations[1].AnimationStartFrame = 30;
	AnimData->DataAnimations[1].AnimationEndFrame = 50;

	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	FFluxPrimeArchetypeEntityCatalog CatalogEntry;
	CatalogEntry.EntityIdentity = Identity;
	CatalogEntry.TotalEntityOnPool = 2;
	Catalog.Add(CatalogEntry);

	TArray<TObjectPtr<UFluxPrimeCrowdsIdentity>> Identities;
	Identities.Add(Identity);
	TArray<TObjectPtr<UFluxPrimeAnimationData>> Animations;
	Animations.Add(AnimData);

	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;
	UInstancedStaticMeshComponent* ISMC = NewObject<UInstancedStaticMeshComponent>(World);
	ISMC->SetNumCustomDataFloats(6);
	ISMC->AddInstance(FTransform::Identity);
	ISMC->AddInstance(FTransform::Identity);
	Components.Add(ISMC);

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	Stores[0].SetTotalEntityCount(2);
	Stores[0].SetActiveEntityCount(2);
	Stores[0].AddBuffer(TAG_StateMappingEntityState, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), 2);
	Stores[0].AddBuffer(TAG_StateMappingLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);
	Stores[0].AddBuffer(TAG_StateMappingBackToPool, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), 2);
	Stores[0].AddBuffer(TAG_StateMappingRequestNotify, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 2);
	Stores[0].AddBuffer(TAG_StateMappingRequestAbility, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), 2);
	Stores[0].AddBuffer(TAG_StateMappingAnimId, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), 2);
	Stores[0].AddBuffer(TAG_StateMappingAnimState, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), 2);
	Stores[0].AddBuffer(TAG_StateMappingAnimTime, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 2);
	Stores[0].AddBuffer(TAG_StateMappingAnimFrame, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 2);
	Stores[0].AddBuffer(TAG_StateMappingAnimCell, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 2);

	UFluxPrimeSystemsConfiguration* SystemsConfig = NewObject<UFluxPrimeSystemsConfiguration>(Outer);

	// 1. StateMachine system
	FInstancedStruct StateMachineFrag = FInstancedStruct::Make(FFluxPrimeCrowdsStateMachineSystem());
	{
		auto& SM = StateMachineFrag.GetMutable<FFluxPrimeCrowdsStateMachineSystem>();
		SM.DataTagConfig.EntityDataStateConfig.EntityDataTag = TAG_StateMappingEntityState;
		SM.DataTagConfig.EntityDataStateConfig.ExpectedStructType = FFluxPrimeWrapperInt8::StaticStruct();
	}
	SystemsConfig->SystemFragments.Add(StateMachineFrag);

	// 2. Animation system
	FInstancedStruct AnimationFrag = FInstancedStruct::Make(FFluxPrimeAnimationSystem());
	{
		auto& Anim = AnimationFrag.GetMutable<FFluxPrimeAnimationSystem>();
		auto& A = *FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("DataTagConfig"))
			->ContainerPtrToValuePtr<FAnimationSystemDataTagConfig>(&Anim);
		A.EntityDataIdConfig = { TAG_StateMappingAnimId, FFluxPrimeWrapperInt16::StaticStruct() };
		A.EntityDataStateConfig = { TAG_StateMappingEntityState, FFluxPrimeWrapperInt8::StaticStruct() };
		A.EntityDataAnimStateConfig = { TAG_StateMappingAnimState, FFluxPrimeWrapperInt8::StaticStruct() };
		A.EntityDataStartTimeAnimConfig = { TAG_StateMappingAnimTime, FFluxPrimeWrapperFloat::StaticStruct() };
		A.EntityDataPreviousFrameAnimConfig = { TAG_StateMappingAnimFrame, FFluxPrimeWrapperFloat::StaticStruct() };
		A.EntityDataCellIdConfig = { TAG_StateMappingAnimCell, FFluxPrimeWrapperInt32::StaticStruct() };
		A.EntityDataTargetLocationConfig = { TAG_StateMappingLocation, TBaseStructure<FVector>::Get() };
		A.EntityDataRequestAnimationNotifyConfig = { TAG_StateMappingRequestNotify, FFluxPrimeWrapperInt32::StaticStruct() };

		auto& Grid = *FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("SpatialGridSystem"))
			->ContainerPtrToValuePtr<FFluxPrimeSpatialGridSystem>(&Anim);
		auto& G = *FindFProperty<FStructProperty>(FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("DataTagConfig"))
			->ContainerPtrToValuePtr<FSpatialGridSystemDataTagConfig>(&Grid);
		G.EntityDataLocationConfig = { TAG_StateMappingLocation, TBaseStructure<FVector>::Get() };
		G.EntityDataCellIdConfig = { TAG_StateMappingAnimCell, FFluxPrimeWrapperInt32::StaticStruct() };
	}
	SystemsConfig->SystemFragments.Add(AnimationFrag);

	// 3. AnimationNotify system with all 4 Crowds notifies
	FInstancedStruct NotifySysFrag = FInstancedStruct::Make(FFluxPrimeCrowdsAnimationNotifySystem());
	{
		auto& NotifySys = NotifySysFrag.GetMutable<FFluxPrimeCrowdsAnimationNotifySystem>();
		auto& NotifyFragments = *FindFProperty<FArrayProperty>(
			FFluxPrimeBaseAnimationNotifySystem::StaticStruct(), TEXT("NotifyFragments"))
			->ContainerPtrToValuePtr<TArray<FInstancedStruct>>(&NotifySys);

		FInstancedStruct AbilityNotifyFrag = FInstancedStruct::Make(FFluxPrimeCrowdsNotifyAbility());
		{
			auto& N = AbilityNotifyFrag.GetMutable<FFluxPrimeCrowdsNotifyAbility>();
			SetNotifyTag(N, TAG_StateMappingNotifyAbility);
			N.DataTagConfig.EntityDataRequestNotifyConfig = { TAG_StateMappingRequestNotify, FFluxPrimeWrapperInt32::StaticStruct() };
			N.DataTagConfig.EntityDataRequestAbilityConfig = { TAG_StateMappingRequestAbility, FFluxPrimeWrapperBool::StaticStruct() };
		}
		NotifyFragments.Add(AbilityNotifyFrag);

		FInstancedStruct DeadNotifyFrag = FInstancedStruct::Make(FFluxPrimeCrowdsNotifyDead());
		{
			auto& N = DeadNotifyFrag.GetMutable<FFluxPrimeCrowdsNotifyDead>();
			SetNotifyTag(N, TAG_StateMappingNotifyDead);
			N.DataTagConfig.EntityDataRequestNotifyConfig = { TAG_StateMappingRequestNotify, FFluxPrimeWrapperInt32::StaticStruct() };
			N.DataTagConfig.EntityDataLocationConfig = { TAG_StateMappingLocation, TBaseStructure<FVector>::Get() };
			N.DataTagConfig.EntityDataRequestBackToPoolConfig = { TAG_StateMappingBackToPool, FFluxPrimeWrapperBool::StaticStruct() };
		}
		NotifyFragments.Add(DeadNotifyFrag);

		FInstancedStruct SfxNotifyFrag = FInstancedStruct::Make(FFluxPrimeCrowdsNotifySpawnSFX());
		{
			auto& N = SfxNotifyFrag.GetMutable<FFluxPrimeCrowdsNotifySpawnSFX>();
			SetNotifyTag(N, TAG_StateMappingNotifySFX);
			N.DataTagConfig.EntityDataRequestNotifyConfig = { TAG_StateMappingRequestNotify, FFluxPrimeWrapperInt32::StaticStruct() };
			N.DataTagConfig.EntityDataLocationConfig = { TAG_StateMappingLocation, TBaseStructure<FVector>::Get() };
		}
		NotifyFragments.Add(SfxNotifyFrag);

		FInstancedStruct VfxNotifyFrag = FInstancedStruct::Make(FFluxPrimeCrowdsNotifySpawnVFX());
		{
			auto& N = VfxNotifyFrag.GetMutable<FFluxPrimeCrowdsNotifySpawnVFX>();
			SetNotifyTag(N, TAG_StateMappingNotifyVFX);
			N.DataTagConfig.EntityDataRequestNotifyConfig = { TAG_StateMappingRequestNotify, FFluxPrimeWrapperInt32::StaticStruct() };
			N.DataTagConfig.EntityDataLocationConfig = { TAG_StateMappingLocation, TBaseStructure<FVector>::Get() };
		}
		NotifyFragments.Add(VfxNotifyFrag);
	}
	SystemsConfig->SystemFragments.Add(NotifySysFrag);

	FFluxPrimeCrowdsSystemsModule Module;
	FindFProperty<FObjectPropertyBase>(FFluxPrimeCrowdsSystemsModule::StaticStruct(), TEXT("SystemsConfiguration"))
		->SetObjectPropertyValue_InContainer(&Module, SystemsConfig);

	// Zero-lambda initialization via GlobalStateTags & GlobalNotifyTags only.
	FFluxPrimeCrowdsSystemsModuleContext ModuleContext;
	ModuleContext.world = World;
	ModuleContext.crowdsComponents = &Components;
	ModuleContext.entityCatalog = &Catalog;
	ModuleContext.resolvedIdentities = &Identities;
	ModuleContext.resolvedAnimationData = &Animations;
	ModuleContext.dataStores = &Stores;
	ModuleContext.hasAuthority = true;
	ModuleContext.GlobalStateTags = StateTable.View();
	ModuleContext.GlobalNotifyTags = NotifyTable.View();
	Module.InitializeSystems(ModuleContext);

	TestTrue(TEXT("SystemsModule initializes cleanly with tag views only"), Module.IsAllDataValid);
	TestEqual(TEXT("Zero failed child systems on valid setup"), Module.GetFailedSystemInitCount(), 0);
	TestFalse(TEXT("HasFailedSystemInit is false on valid setup"), Module.HasFailedSystemInit());

	auto* SM = Module.GetSystem<FFluxPrimeCrowdsStateMachineSystem>();
	auto* Anim = Module.GetSystem<FFluxPrimeAnimationSystem>();
	auto* NotifySys = Module.GetSystem<FFluxPrimeCrowdsAnimationNotifySystem>();
	if (!TestNotNull(TEXT("StateMachine registered"), SM) ||
		!TestNotNull(TEXT("Animation registered"), Anim) ||
		!TestNotNull(TEXT("AnimationNotify registered"), NotifySys))
	{
		World->DestroyWorld(false);
		return false;
	}
	TestTrue(TEXT("StateMachine valid via GlobalStateTags"), SM->IsAllDataValid);
	TestTrue(TEXT("Animation valid via GlobalStateTags/GlobalNotifyTags"), Anim->IsAllDataValid);
	TestTrue(TEXT("AnimationNotify valid via GlobalNotifyTags"), NotifySys->IsAllDataValid);

	const TArray<FInstancedStruct>& RuntimeNotifies = NotifySys->GetNotifyFragments();
	if (TestEqual(TEXT("All 4 Crowds notifies registered"), RuntimeNotifies.Num(), 4))
	{
		const auto* AbilityN = RuntimeNotifies[0].GetPtr<FFluxPrimeCrowdsNotifyAbility>();
		const auto* DeadN = RuntimeNotifies[1].GetPtr<FFluxPrimeCrowdsNotifyDead>();
		const auto* SfxN = RuntimeNotifies[2].GetPtr<FFluxPrimeCrowdsNotifySpawnSFX>();
		const auto* VfxN = RuntimeNotifies[3].GetPtr<FFluxPrimeCrowdsNotifySpawnVFX>();
		TestEqual(TEXT("NotifyAbility resolved id 0"), AbilityN->GetNotifyID(), 0);
		TestEqual(TEXT("NotifyDead resolved id 1"), DeadN->GetNotifyID(), 1);
		TestEqual(TEXT("NotifySpawnSFX resolved id 2"), SfxN->GetNotifyID(), 2);
		TestEqual(TEXT("NotifySpawnVFX resolved id 3"), VfxN->GetNotifyID(), 3);
		TestTrue(TEXT("NotifyAbility valid"), AbilityN->IsDataValid());
		TestTrue(TEXT("NotifyDead valid"), DeadN->IsDataValid());
		TestTrue(TEXT("NotifySpawnSFX valid"), SfxN->IsDataValid());
		TestTrue(TEXT("NotifySpawnVFX valid"), VfxN->IsDataValid());
	}

	// Fire Ability (0) on row 0 and Dead (1) on row 1 via NotifySys->ExecuteSystem.
	auto* RequestBuf = reinterpret_cast<FFluxPrimeWrapperInt32*>(
		Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_StateMappingRequestNotify)));
	auto* AbilityBuf = reinterpret_cast<FFluxPrimeWrapperBool*>(
		Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_StateMappingRequestAbility)));
	auto* PoolBuf = reinterpret_cast<FFluxPrimeWrapperBool*>(
		Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_StateMappingBackToPool)));
	RequestBuf[0].ValueInt32 = 0;
	RequestBuf[1].ValueInt32 = 1;
	AbilityBuf[0].ValueBool = false;
	PoolBuf[1].ValueBool = false;

	NotifySys->ExecuteSystem(0.016f, Stores);
	TestTrue(TEXT("NotifyAbility executed using table-resolved id 0"), AbilityBuf[0].ValueBool);
	TestEqual(TEXT("NotifyAbility consumed row 0 request"), RequestBuf[0].ValueInt32, INDEX_NONE);
	TestTrue(TEXT("NotifyDead executed using table-resolved id 1"), PoolBuf[1].ValueBool);
	TestEqual(TEXT("NotifyDead consumed row 1 request"), RequestBuf[1].ValueInt32, INDEX_NONE);

	// Direct unregistered notify tag & empty-both safety checks across notifies.
	{
		FFluxPrimeCrowdsNotifyDead UnregisteredDead;
		SetNotifyTag(UnregisteredDead, TAG_StateMappingNotifyUnknown);
		UnregisteredDead.DataTagConfig.EntityDataRequestNotifyConfig = { TAG_StateMappingRequestNotify, FFluxPrimeWrapperInt32::StaticStruct() };
		UnregisteredDead.DataTagConfig.EntityDataLocationConfig = { TAG_StateMappingLocation, TBaseStructure<FVector>::Get() };
		UnregisteredDead.DataTagConfig.EntityDataRequestBackToPoolConfig = { TAG_StateMappingBackToPool, FFluxPrimeWrapperBool::StaticStruct() };
		FFluxPrimeCrowdsNotifyDeadContext Ctx;
		Ctx.GlobalNotifyTags = NotifyTable.View();
		Ctx.dataStores = &Stores;
		UnregisteredDead.Initialized(Ctx);
		TestEqual(TEXT("Unregistered notify tag yields INDEX_NONE"), UnregisteredDead.GetNotifyID(), INDEX_NONE);
		TestFalse(TEXT("Unregistered notify tag invalidates fragment"), UnregisteredDead.IsDataValid());

		FFluxPrimeCrowdsNotifySpawnSFX EmptySfx;
		SetNotifyTag(EmptySfx, TAG_StateMappingNotifySFX);
		EmptySfx.DataTagConfig.EntityDataRequestNotifyConfig = { TAG_StateMappingRequestNotify, FFluxPrimeWrapperInt32::StaticStruct() };
		EmptySfx.DataTagConfig.EntityDataLocationConfig = { TAG_StateMappingLocation, TBaseStructure<FVector>::Get() };
		FFluxPrimeCrowdsNotifySpawnSFXContext SfxCtx;
		SfxCtx.world = World;
		SfxCtx.dataStores = &Stores;
		EmptySfx.Initialized(SfxCtx);
		TestEqual(TEXT("Empty GlobalNotifyTags + null getNotifyID yields INDEX_NONE"), EmptySfx.GetNotifyID(), INDEX_NONE);
		TestFalse(TEXT("Empty notify lookup invalidates fragment without crashing"), EmptySfx.IsDataValid());
	}

	// Child system init-failure telemetry: add 2 broken systems (unconfigured tags) alongside valid ones.
	SystemsConfig->SystemFragments.Add(FInstancedStruct::Make(FFluxPrimeHealthSystem()));
	SystemsConfig->SystemFragments.Add(FInstancedStruct::Make(FFluxPrimeMovementSystem()));
	AddExpectedError(TEXT("was not found in this archetype's data store"), EAutomationExpectedErrorFlags::Contains, 2);
	Module.InitializeSystems(ModuleContext);
	TestTrue(TEXT("Module still completes initialization when child systems fail"), Module.IsAllDataValid);
	TestTrue(TEXT("HasFailedSystemInit surfaces broken child systems"), Module.HasFailedSystemInit());
	TestEqual(TEXT("GetFailedSystemInitCount counts both invalid child systems"),
		Module.GetFailedSystemInitCount(), 2);

	// Re-initializing after removing broken systems resets telemetry cleanly.
	SystemsConfig->SystemFragments.SetNum(3);
	Module.InitializeSystems(ModuleContext);
	TestEqual(TEXT("Re-init resets FailedSystemInitCount to 0"), Module.GetFailedSystemInitCount(), 0);
	TestFalse(TEXT("Re-init resets HasFailedSystemInit to false"), Module.HasFailedSystemInit());

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsSystemsModuleOrderValidationTest,
	"FluxPrime.Crowds.SystemsModule.OrderClassValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsSystemsModuleOrderValidationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world created"), World)) return false;

	UObject* Outer = GetTransientPackage();

	// 0 archetypes keeps TryInitializedData loops empty so ValidateSystemOrder is tested in isolation.
	TArray<FFluxPrimeArchetypeEntityCatalog> EmptyCatalog;
	TArray<TObjectPtr<UFluxPrimeCrowdsIdentity>> EmptyIdentities;
	TArray<TObjectPtr<UFluxPrimeAnimationData>> EmptyAnimations;
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> EmptyComponents;
	TArray<FFluxPrimeArchetypeDataStore> EmptyStores;

	auto MakeClientSystem = [](FInstancedStruct Fragment)
	{
		if (FFluxPrimeBaseSystem* Base = Fragment.GetMutablePtr<FFluxPrimeBaseSystem>())
		{
			Base->AvailableOnLocalServer = true;
			Base->AvailableOnLocalClient = true;
		}
		return Fragment;
	};

	auto InitWithFragments = [&](const TArray<FInstancedStruct>& Fragments, bool bHasAuthority)
	{
		UFluxPrimeSystemsConfiguration* Config = NewObject<UFluxPrimeSystemsConfiguration>(Outer);
		Config->SystemFragments = Fragments;

		FFluxPrimeCrowdsSystemsModule Module;
		FindFProperty<FObjectPropertyBase>(FFluxPrimeCrowdsSystemsModule::StaticStruct(), TEXT("SystemsConfiguration"))
			->SetObjectPropertyValue_InContainer(&Module, Config);

		FFluxPrimeCrowdsSystemsModuleContext Context;
		Context.world = World;
		Context.crowdsComponents = &EmptyComponents;
		Context.entityCatalog = &EmptyCatalog;
		Context.resolvedIdentities = &EmptyIdentities;
		Context.resolvedAnimationData = &EmptyAnimations;
		Context.dataStores = &EmptyStores;
		Context.hasAuthority = bHasAuthority;
		Module.InitializeSystems(Context);
		return Module;
	};

	// 1. Valid client order: Health(3), Movement(5), Compact(9), Snapshot(10), Interpolation(12), KillEvent(Neutral=11), Render(13).
	{
		TArray<FInstancedStruct> ValidOrder;
		ValidOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeHealthSystem())));
		ValidOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeMovementSystem())));
		ValidOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeCrowdsCompactSystem())));
		ValidOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeCrowdsSnapshotSystem())));
		ValidOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeVisualInterpolationSystem())));
		ValidOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeCrowdsKillEventSystem()))); // Neutral allowed after Interp
		ValidOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeRenderSystem())));

		FFluxPrimeCrowdsSystemsModule Module = InitWithFragments(ValidOrder, false);
		TestTrue(TEXT("Valid EFluxPrimeOrderClass client order initializes with zero order errors"), Module.IsAllDataValid);
	}

	// 2. Non-hardcoded order classes (Compact, Health) AND Prerequisite (Movement) placed AFTER Interpolation must error.
	{
		TArray<FInstancedStruct> BadPreInterpOrder;
		BadPreInterpOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeVisualInterpolationSystem()))); // 0
		BadPreInterpOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeMovementSystem())));            // 1
		BadPreInterpOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeCrowdsCompactSystem())));       // 2
		BadPreInterpOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeHealthSystem())));              // 3
		BadPreInterpOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeCrowdsKillEventSystem())));     // 4 (Neutral -> no error)
		BadPreInterpOrder.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeRenderSystem())));              // 5

		AddExpectedError(TEXT("FFluxPrimeMovementSystem \\(index 1\\) must run before FFluxPrimeVisualInterpolationSystem \\(index 0\\)"),
			EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("FFluxPrimeCrowdsCompactSystem \\(index 2\\) must run before FFluxPrimeVisualInterpolationSystem \\(index 0\\)"),
			EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("FFluxPrimeHealthSystem \\(index 3\\) must run before FFluxPrimeVisualInterpolationSystem \\(index 0\\)"),
			EAutomationExpectedErrorFlags::Contains, 1);
		InitWithFragments(BadPreInterpOrder, false);
	}

	// 3. Duplicate system instance after Interpolation is caught (old GetSystemOrder<T>() only checked index 0).
	{
		TArray<FInstancedStruct> DupAfterInterp;
		DupAfterInterp.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeMovementSystem())));            // 0 (valid)
		DupAfterInterp.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeVisualInterpolationSystem()))); // 1
		DupAfterInterp.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeMovementSystem())));            // 2 (invalid!)

		AddExpectedError(TEXT("FFluxPrimeMovementSystem \\(index 2\\) must run before FFluxPrimeVisualInterpolationSystem \\(index 1\\)"),
			EAutomationExpectedErrorFlags::Contains, 1);
		InitWithFragments(DupAfterInterp, false);
	}

	// 4. Render placed BEFORE Interpolation triggers the REF-032 Render error.
	{
		TArray<FInstancedStruct> RenderBeforeInterp;
		RenderBeforeInterp.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeRenderSystem())));              // 0
		RenderBeforeInterp.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeVisualInterpolationSystem()))); // 1

		AddExpectedError(TEXT("FFluxPrimeRenderSystem \\(index 0\\) must run after FFluxPrimeVisualInterpolationSystem \\(index 1\\)"),
			EAutomationExpectedErrorFlags::Contains, 1);
		InitWithFragments(RenderBeforeInterp, false);
	}

	// 5. Server authority without active Interpolation (AvailableOnLocalServer = false) produces zero REF-032 errors.
	{
		TArray<FInstancedStruct> ServerNoInterp;
		ServerNoInterp.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeRenderSystem())));
		FInstancedStruct ClientOnlyInterp = FInstancedStruct::Make(FFluxPrimeVisualInterpolationSystem());
		ClientOnlyInterp.GetMutable<FFluxPrimeVisualInterpolationSystem>().AvailableOnLocalServer = false;
		ClientOnlyInterp.GetMutable<FFluxPrimeVisualInterpolationSystem>().AvailableOnLocalClient = true;
		ServerNoInterp.Add(ClientOnlyInterp);
		ServerNoInterp.Add(MakeClientSystem(FInstancedStruct::Make(FFluxPrimeCrowdsCompactSystem())));

		FFluxPrimeCrowdsSystemsModule Module = InitWithFragments(ServerNoInterp, true);
		TestTrue(TEXT("Inactive client-only Interpolation produces zero order errors on server"), Module.IsAllDataValid);
	}

	World->DestroyWorld(false);
	return true;
}
#endif
