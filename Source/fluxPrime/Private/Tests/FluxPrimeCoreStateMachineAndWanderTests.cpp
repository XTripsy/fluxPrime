#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Modules/FluxPrimeSystemsModule.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineSystem.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateTransition.h"
#include "Generics/Systems/FluxPrimeWanderTargetSystem.h"
#include "Generics/Systems/StateMachine/FluxPrimeCoreStates.h"
#include "Generics/Systems/StateMachine/FluxPrimeCoreTransitions.h"
#include "FluxPrimePolymorphicNotifyAbilityTestTypes.h"
#include "NativeGameplayTags.h"
#include "UObject/Package.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14StateIdle, "FluxPrime.Test.Card14.State.Idle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14StateWalk, "FluxPrime.Test.Card14.State.Walk");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14StateStop, "FluxPrime.Test.Card14.State.Stop");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14StateDead, "FluxPrime.Test.Card14.State.Dead");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14StateUnknown, "FluxPrime.Test.Card14.State.Unknown");

UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14DataState, "FluxPrime.Test.Card14.Data.State");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14DataLocation, "FluxPrime.Test.Card14.Data.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14DataTarget, "FluxPrime.Test.Card14.Data.TargetLocation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14DataMaxSpeed, "FluxPrime.Test.Card14.Data.MaxSpeed");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14DataHasTarget, "FluxPrime.Test.Card14.Data.HasTarget");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14DataHealth, "FluxPrime.Test.Card14.Data.Health");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14DataCounter32, "FluxPrime.Test.Card14.Data.Counter32");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14DataRank8, "FluxPrime.Test.Card14.Data.Rank8");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14DataAmmoU16, "FluxPrime.Test.Card14.Data.AmmoU16");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14DataNeedReplan, "FluxPrime.Test.Card14.Data.NeedReplan");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCard14DataMissing, "FluxPrime.Test.Card14.Data.Missing");

namespace
{
FFluxPrimeDataConfig MakeCard14DataConfig(const FGameplayTag Tag, UScriptStruct* StructType)
{
	FFluxPrimeDataConfig Config;
	Config.EntityDataTag = Tag;
	Config.ExpectedStructType = StructType;
	return Config;
}

FFluxPrimeTransitionFragment MakeCard14TransitionFragment(const FGameplayTag FromTag, const FGameplayTag ToTag,
	FInstancedStruct Condition)
{
	FFluxPrimeTransitionFragment Fragment;
	Fragment.FromStateTag = FromTag;
	Fragment.ToStateTag = ToTag;
	Fragment.TransitionFragment = MoveTemp(Condition);
	return Fragment;
}

UFluxPrimeTestAbilityEntityConfig* MakeCard14EntityConfig(UObject* Outer, UFluxPrimeStateConfiguration* StateConfig)
{
	UFluxPrimeTestAbilityEntityConfig* Entity = NewObject<UFluxPrimeTestAbilityEntityConfig>(Outer);
	Entity->StateIdentity = StateConfig;
	return Entity;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeCoreStateMachineRegistrationAndExecutionTest,
	"FluxPrime.Core.StateMachine.NeutralRegistrationsAndExecution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCoreStateMachineRegistrationAndExecutionTest::RunTest(const FString& Parameters)
{
	// 1. Verify NAME_None registrations owned by "fluxPrime".
	const FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();
	const FName CoreOwner(TEXT("fluxPrime"));

	const TArray<UScriptStruct*> NeutralStates = Registry.GetRegisteredStateStructs(NAME_None);
	TestTrue(TEXT("FFluxPrimeIdleState registered under NAME_None"),
		NeutralStates.Contains(FFluxPrimeIdleState::StaticStruct()));
	TestTrue(TEXT("FFluxPrimeWalkState registered under NAME_None"),
		NeutralStates.Contains(FFluxPrimeWalkState::StaticStruct()));
	TestTrue(TEXT("FFluxPrimeStopMovementState registered under NAME_None"),
		NeutralStates.Contains(FFluxPrimeStopMovementState::StaticStruct()));

	const TArray<UScriptStruct*> NeutralTransitions = Registry.GetRegisteredTransitionStructs(NAME_None);
	TestTrue(TEXT("FFluxPrimeDistanceTransition registered under NAME_None"),
		NeutralTransitions.Contains(FFluxPrimeDistanceTransition::StaticStruct()));
	TestTrue(TEXT("FFluxPrimeBoolTransition registered under NAME_None"),
		NeutralTransitions.Contains(FFluxPrimeBoolTransition::StaticStruct()));
	TestTrue(TEXT("FFluxPrimeIntThresholdTransition registered under NAME_None"),
		NeutralTransitions.Contains(FFluxPrimeIntThresholdTransition::StaticStruct()));

	const TArray<UScriptStruct*> NeutralWrappers = Registry.GetRegisteredTransitionWrapperStructs(NAME_None);
	TestTrue(TEXT("FFluxPrimeStateTransition registered under NAME_None"),
		NeutralWrappers.Contains(FFluxPrimeStateTransition::StaticStruct()));
	TestEqual(TEXT("FFluxPrimeStateTransition is default NAME_None wrapper"),
		Registry.GetDefaultTransitionWrapper(NAME_None), FFluxPrimeStateTransition::StaticStruct());

	if (const FFluxPrimeRegisteredStateType* IdleEntry = Registry.FindState(FFluxPrimeIdleState::StaticStruct()))
	{
		TestEqual(TEXT("Idle state owner is fluxPrime"), IdleEntry->OwnerModule, CoreOwner);
		TestTrue(TEXT("Idle state domain is NAME_None"), IdleEntry->DomainName.IsNone());
	}
	if (const FFluxPrimeRegisteredStateType* StopEntry = Registry.FindState(FFluxPrimeStopMovementState::StaticStruct()))
	{
		TestEqual(TEXT("StopMovement state owner is fluxPrime"), StopEntry->OwnerModule, CoreOwner);
		TestTrue(TEXT("StopMovement state domain is NAME_None"), StopEntry->DomainName.IsNone());
	}
	if (const FFluxPrimeRegisteredTransitionWrapperType* WrapperEntry =
		Registry.FindTransitionWrapper(FFluxPrimeStateTransition::StaticStruct()))
	{
		TestEqual(TEXT("Core transition wrapper owner is fluxPrime"), WrapperEntry->OwnerModule, CoreOwner);
		TestTrue(TEXT("Core transition wrapper domain is NAME_None"), WrapperEntry->DomainName.IsNone());
		TestTrue(TEXT("Core transition wrapper marked default"), WrapperEntry->bDefaultWrapper);
	}

	// 2. Build a neutral archetype with Idle -> Walk -> StopMovement -> Dead pipeline and run via FFluxPrimeSystemsModule.
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.Emplace();
	Stores[0].SetTotalEntityCount(3);
	Stores[0].SetActiveEntityCount(2);
	Stores[0].AddBuffer(TagCard14DataState, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), 3);
	Stores[0].AddBuffer(TagCard14DataLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 3);
	Stores[0].AddBuffer(TagCard14DataTarget, TBaseStructure<FVector>::Get(), sizeof(FVector), 3);
	Stores[0].AddBuffer(TagCard14DataMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 3);
	Stores[0].AddBuffer(TagCard14DataHasTarget, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), 3);
	Stores[0].AddBuffer(TagCard14DataHealth, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), 3);

	int16 StateID = INDEX_NONE;
	int16 LocID = INDEX_NONE;
	int16 TargetID = INDEX_NONE;
	int16 MaxSpeedID = INDEX_NONE;
	int16 HasTargetID = INDEX_NONE;
	int16 HealthID = INDEX_NONE;
	TestTrue(TEXT("State buffer resolved"), Stores[0].TryResolveTag(TagCard14DataState, FFluxPrimeWrapperInt8::StaticStruct(), StateID));
	TestTrue(TEXT("Location buffer resolved"), Stores[0].TryResolveTag(TagCard14DataLocation, TBaseStructure<FVector>::Get(), LocID));
	TestTrue(TEXT("Target buffer resolved"), Stores[0].TryResolveTag(TagCard14DataTarget, TBaseStructure<FVector>::Get(), TargetID));
	TestTrue(TEXT("MaxSpeed buffer resolved"), Stores[0].TryResolveTag(TagCard14DataMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct(), MaxSpeedID));
	TestTrue(TEXT("HasTarget buffer resolved"), Stores[0].TryResolveTag(TagCard14DataHasTarget, FFluxPrimeWrapperBool::StaticStruct(), HasTargetID));
	TestTrue(TEXT("Health buffer resolved"), Stores[0].TryResolveTag(TagCard14DataHealth, FFluxPrimeWrapperInt16::StaticStruct(), HealthID));

	auto* StatesBuf = reinterpret_cast<FFluxPrimeWrapperInt8*>(Stores[0].GetRawBufferData(StateID));
	auto* LocsBuf = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(LocID));
	auto* TargetsBuf = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(TargetID));
	auto* SpeedsBuf = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(MaxSpeedID));
	auto* HasTargetBuf = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(HasTargetID));
	auto* HealthBuf = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(HealthID));

	// Global state table: 0=Idle, 1=Walk, 2=Stop, 3=Dead.
	const TArray<FGameplayTag> GlobalStateTags = {
		TagCard14StateIdle.GetTag(),
		TagCard14StateWalk.GetTag(),
		TagCard14StateStop.GetTag(),
		TagCard14StateDead.GetTag()
	};

	// Entity 0 starts in Idle with HasTarget=true, far from target, healthy.
	StatesBuf[0].ValueInt8 = 0;
	LocsBuf[0] = FVector(0.0, 0.0, 0.0);
	TargetsBuf[0] = FVector(500.0, 0.0, 0.0);
	SpeedsBuf[0].ValueFloat = 300.0f;
	HasTargetBuf[0].ValueBool = true;
	HealthBuf[0].ValueInt16 = 100;

	// Entity 1 starts in Idle with HasTarget=false (must remain Idle).
	StatesBuf[1].ValueInt8 = 0;
	LocsBuf[1] = FVector(0.0, 0.0, 0.0);
	TargetsBuf[1] = FVector(500.0, 0.0, 0.0);
	SpeedsBuf[1].ValueFloat = 300.0f;
	HasTargetBuf[1].ValueBool = false;
	HealthBuf[1].ValueInt16 = 100;

	// Inactive row 2 must never be modified.
	StatesBuf[2].ValueInt8 = 2;
	SpeedsBuf[2].ValueFloat = 250.0f;

	UObject* Outer = GetTransientPackage();
	UFluxPrimeStateConfiguration* StateConfig = NewObject<UFluxPrimeStateConfiguration>(Outer);

	// Slot 0: Idle -> Walk when HasTarget == true
	{
		FFluxPrimeStateDataEditor& Slot = StateConfig->StateData.AddDefaulted_GetRef();
		Slot.IdentityState = TagCard14StateIdle;
		Slot.State.InitializeAs<FFluxPrimeIdleState>();

		FInstancedStruct BoolCond = FInstancedStruct::Make<FFluxPrimeBoolTransition>();
		auto& BoolTrans = BoolCond.GetMutable<FFluxPrimeBoolTransition>();
		BoolTrans.DataTagConfig.EntityDataBoolConfig =
			MakeCard14DataConfig(TagCard14DataHasTarget, FFluxPrimeWrapperBool::StaticStruct());
		BoolTrans.bExpectedValue = true;

		FInstancedStruct Wrapper = FInstancedStruct::Make<FFluxPrimeStateTransition>();
		Wrapper.GetMutable<FFluxPrimeStateTransition>().AddFragment(
			MakeCard14TransitionFragment(TagCard14StateIdle, TagCard14StateWalk, MoveTemp(BoolCond)));
		Slot.Transition = MoveTemp(Wrapper);
	}

	// Slot 1: Walk -> Stop when Dist2D(Location, Target) <= 50
	{
		FFluxPrimeStateDataEditor& Slot = StateConfig->StateData.AddDefaulted_GetRef();
		Slot.IdentityState = TagCard14StateWalk;
		Slot.State.InitializeAs<FFluxPrimeWalkState>();

		FInstancedStruct DistCond = FInstancedStruct::Make<FFluxPrimeDistanceTransition>();
		auto& DistTrans = DistCond.GetMutable<FFluxPrimeDistanceTransition>();
		DistTrans.DataTagConfig.EntityDataLocationConfig =
			MakeCard14DataConfig(TagCard14DataLocation, TBaseStructure<FVector>::Get());
		DistTrans.DataTagConfig.EntityDataTargetLocationConfig =
			MakeCard14DataConfig(TagCard14DataTarget, TBaseStructure<FVector>::Get());
		DistTrans.Threshold = 50.0f;
		DistTrans.Comparison = EFluxPrimeCompareOp::LessEqual;

		FInstancedStruct Wrapper = FInstancedStruct::Make<FFluxPrimeStateTransition>();
		Wrapper.GetMutable<FFluxPrimeStateTransition>().AddFragment(
			MakeCard14TransitionFragment(TagCard14StateWalk, TagCard14StateStop, MoveTemp(DistCond)));
		Slot.Transition = MoveTemp(Wrapper);
	}

	// Slot 2: Stop (FFluxPrimeStopMovementState zeroes MaxSpeed) -> Dead when Health <= 0
	{
		FFluxPrimeStateDataEditor& Slot = StateConfig->StateData.AddDefaulted_GetRef();
		Slot.IdentityState = TagCard14StateStop;

		FInstancedStruct StopState = FInstancedStruct::Make<FFluxPrimeStopMovementState>();
		StopState.GetMutable<FFluxPrimeStopMovementState>().DataTagConfig.EntityDataMaxSpeedConfig =
			MakeCard14DataConfig(TagCard14DataMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct());
		Slot.State = MoveTemp(StopState);

		FInstancedStruct HealthCond = FInstancedStruct::Make<FFluxPrimeIntThresholdTransition>();
		auto& IntTrans = HealthCond.GetMutable<FFluxPrimeIntThresholdTransition>();
		IntTrans.DataTagConfig.EntityDataIntConfig =
			MakeCard14DataConfig(TagCard14DataHealth, FFluxPrimeWrapperInt16::StaticStruct());
		IntTrans.Threshold = 0;
		IntTrans.Comparison = EFluxPrimeCompareOp::LessEqual;

		FInstancedStruct Wrapper = FInstancedStruct::Make<FFluxPrimeStateTransition>();
		Wrapper.GetMutable<FFluxPrimeStateTransition>().AddFragment(
			MakeCard14TransitionFragment(TagCard14StateStop, TagCard14StateDead, MoveTemp(HealthCond)));
		Slot.Transition = MoveTemp(Wrapper);
	}

	// Slot 3: Dead (Idle/no-op marker)
	{
		FFluxPrimeStateDataEditor& Slot = StateConfig->StateData.AddDefaulted_GetRef();
		Slot.IdentityState = TagCard14StateDead;
		Slot.State.InitializeAs<FFluxPrimeIdleState>();
	}

	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	Catalog.AddDefaulted();
	Catalog[0].EntityIdentity = MakeCard14EntityConfig(Outer, StateConfig);
	Catalog[0].TotalEntityOnPool = 3;

	UFluxPrimeSystemsConfiguration* SystemsConfig = NewObject<UFluxPrimeSystemsConfiguration>(Outer);
	{
		FInstancedStruct FsmFragment = FInstancedStruct::Make<FFluxPrimeStateMachineSystem>();
		auto& Fsm = FsmFragment.GetMutable<FFluxPrimeStateMachineSystem>();
		TestEqual(TEXT("FFluxPrimeStateMachineSystem order class is StateMachine"),
			Fsm.GetOrderClass(), EFluxPrimeOrderClass::StateMachine);
		Fsm.DataTagConfig.EntityDataStateConfig =
			MakeCard14DataConfig(TagCard14DataState, FFluxPrimeWrapperInt8::StaticStruct());
		SystemsConfig->SystemFragments.Add(MoveTemp(FsmFragment));
	}

	FFluxPrimeSystemsModule SystemsModule;
	SystemsModule.SetSystemsConfiguration(SystemsConfig);

	FFluxPrimeSystemInitContext InitCtx;
	InitCtx.DataStores = &Stores;
	InitCtx.EntityCatalog = &Catalog;
	InitCtx.GlobalStateTags = GlobalStateTags;
	InitCtx.bHasAuthority = true;

	SystemsModule.InitializeSystems(InitCtx);
	TestTrue(TEXT("SystemsModule initialized cleanly with FFluxPrimeStateMachineSystem"), SystemsModule.IsAllDataValid);
	TestFalse(TEXT("Zero child init failures"), SystemsModule.HasFailedSystemInit());
	TestFalse(TEXT("Zero order violations"), SystemsModule.HasOrderViolations());

	FFluxPrimeStateMachineSystem* RuntimeFsm = SystemsModule.GetSystem<FFluxPrimeStateMachineSystem>();
	TestNotNull(TEXT("FFluxPrimeStateMachineSystem resolved via polymorphic SystemsModule"), RuntimeFsm);
	if (RuntimeFsm)
	{
		TestTrue(TEXT("Runtime FSM is valid"), RuntimeFsm->IsAllDataValid);
		TestEqual(TEXT("RuntimeStateData copied 1 archetype"), RuntimeFsm->GetRuntimeStateData().Num(), 1);
		TestEqual(TEXT("RuntimeDataStateMachine created 1 archetype table"),
			RuntimeFsm->GetRuntimeDataStateMachine().Num(), 1);
	}

	// Tick 1: Entity 0 transitions Idle (0) -> Walk (1); Entity 1 stays Idle (0).
	SystemsModule.ExecuteModule(0.016f, Stores);
	TestEqual(TEXT("Tick 1: Entity 0 moved Idle -> Walk"), StatesBuf[0].ValueInt8, int8(1));
	TestEqual(TEXT("Tick 1: Entity 1 stayed Idle"), StatesBuf[1].ValueInt8, int8(0));
	TestTrue(TEXT("Tick 1: Entity 0 speed preserved while entering Walk"), FMath::IsNearlyEqual(SpeedsBuf[0].ValueFloat, 300.0f));

	// Tick 2: Entity 0 still far from target -> stays Walk (1).
	SystemsModule.ExecuteModule(0.016f, Stores);
	TestEqual(TEXT("Tick 2: Entity 0 stays Walk while far from target"), StatesBuf[0].ValueInt8, int8(1));

	// Move Entity 0 within 2D acceptance (large Z difference must be ignored by Dist2D).
	LocsBuf[0] = FVector(470.0, 0.0, 999.0);
	SystemsModule.ExecuteModule(0.016f, Stores);
	TestEqual(TEXT("Tick 3: Entity 0 transitioned Walk -> Stop on 2D arrival"), StatesBuf[0].ValueInt8, int8(2));

	// Tick 4: Entity 0 executes FFluxPrimeStopMovementState (zeroes MaxSpeed) and stays Stop while Health=100.
	SystemsModule.ExecuteModule(0.016f, Stores);
	TestTrue(TEXT("Tick 4: StopMovementState zeroed Entity 0 MaxSpeed"), FMath::IsNearlyEqual(SpeedsBuf[0].ValueFloat, 0.0f));
	TestEqual(TEXT("Tick 4: Entity 0 stays Stop while healthy"), StatesBuf[0].ValueInt8, int8(2));
	TestTrue(TEXT("Tick 4: Inactive row 2 MaxSpeed untouched"), FMath::IsNearlyEqual(SpeedsBuf[2].ValueFloat, 250.0f));

	// Tick 5: Drop Entity 0 Health to 0 -> Stop -> Dead (3).
	HealthBuf[0].ValueInt16 = 0;
	SystemsModule.ExecuteModule(0.016f, Stores);
	TestEqual(TEXT("Tick 5: Entity 0 transitioned Stop -> Dead on Health <= 0"), StatesBuf[0].ValueInt8, int8(3));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeCoreStatesAndTransitionsUnitTest,
	"FluxPrime.Core.StateMachine.CoreStatesTransitionsAndErrorGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCoreStatesAndTransitionsUnitTest::RunTest(const FString& Parameters)
{
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.Emplace();
	Stores[0].SetTotalEntityCount(2);
	Stores[0].SetActiveEntityCount(1);
	Stores[0].AddBuffer(TagCard14DataLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);
	Stores[0].AddBuffer(TagCard14DataTarget, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);
	Stores[0].AddBuffer(TagCard14DataMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 2);
	Stores[0].AddBuffer(TagCard14DataHasTarget, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), 2);
	Stores[0].AddBuffer(TagCard14DataHealth, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), 2);
	Stores[0].AddBuffer(TagCard14DataCounter32, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 2);
	Stores[0].AddBuffer(TagCard14DataRank8, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), 2);
	Stores[0].AddBuffer(TagCard14DataAmmoU16, FFluxPrimeWrapperUint16::StaticStruct(), sizeof(FFluxPrimeWrapperUint16), 2);

	int16 LocID = INDEX_NONE;
	int16 TargetID = INDEX_NONE;
	int16 SpeedID = INDEX_NONE;
	int16 BoolID = INDEX_NONE;
	int16 Int16ID = INDEX_NONE;
	int16 Int32ID = INDEX_NONE;
	int16 Int8ID = INDEX_NONE;
	int16 Uint16ID = INDEX_NONE;
	TestTrue(TEXT("Resolve Loc"), Stores[0].TryResolveTag(TagCard14DataLocation, TBaseStructure<FVector>::Get(), LocID));
	TestTrue(TEXT("Resolve Target"), Stores[0].TryResolveTag(TagCard14DataTarget, TBaseStructure<FVector>::Get(), TargetID));
	TestTrue(TEXT("Resolve Speed"), Stores[0].TryResolveTag(TagCard14DataMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct(), SpeedID));
	TestTrue(TEXT("Resolve Bool"), Stores[0].TryResolveTag(TagCard14DataHasTarget, FFluxPrimeWrapperBool::StaticStruct(), BoolID));
	TestTrue(TEXT("Resolve Int16"), Stores[0].TryResolveTag(TagCard14DataHealth, FFluxPrimeWrapperInt16::StaticStruct(), Int16ID));
	TestTrue(TEXT("Resolve Int32"), Stores[0].TryResolveTag(TagCard14DataCounter32, FFluxPrimeWrapperInt32::StaticStruct(), Int32ID));
	TestTrue(TEXT("Resolve Int8"), Stores[0].TryResolveTag(TagCard14DataRank8, FFluxPrimeWrapperInt8::StaticStruct(), Int8ID));
	TestTrue(TEXT("Resolve Uint16"), Stores[0].TryResolveTag(TagCard14DataAmmoU16, FFluxPrimeWrapperUint16::StaticStruct(), Uint16ID));

	auto* Locs = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(LocID));
	auto* Targets = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(TargetID));
	auto* Speeds = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(SpeedID));
	auto* Bools = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(BoolID));
	auto* Int16s = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(Int16ID));
	auto* Int32s = reinterpret_cast<FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(Int32ID));
	auto* Int8s = reinterpret_cast<FFluxPrimeWrapperInt8*>(Stores[0].GetRawBufferData(Int8ID));
	auto* Uint16s = reinterpret_cast<FFluxPrimeWrapperUint16*>(Stores[0].GetRawBufferData(Uint16ID));

	// 1. FFluxPrimeDistanceTransition across all 6 EFluxPrimeCompareOp operators.
	Locs[0] = FVector(0.0, 0.0, 0.0);
	Targets[0] = FVector(100.0, 0.0, 500.0); // 2D distance == 100.0

	FFluxPrimeDistanceTransition DistTrans;
	DistTrans.DataTagConfig.EntityDataLocationConfig =
		MakeCard14DataConfig(TagCard14DataLocation, TBaseStructure<FVector>::Get());
	DistTrans.DataTagConfig.EntityDataTargetLocationConfig =
		MakeCard14DataConfig(TagCard14DataTarget, TBaseStructure<FVector>::Get());
	DistTrans.Threshold = 100.0f;
	DistTrans.Initialized(Stores);
	TestTrue(TEXT("DistanceTransition valid"), DistTrans.IsDataValid());

	DistTrans.Comparison = EFluxPrimeCompareOp::Equal;
	TestTrue(TEXT("Dist 100 == 100"), DistTrans.ExecuteTransition(0, 0, Stores[0]));
	DistTrans.Comparison = EFluxPrimeCompareOp::NotEqual;
	TestFalse(TEXT("Dist 100 != 100 is false"), DistTrans.ExecuteTransition(0, 0, Stores[0]));
	DistTrans.Comparison = EFluxPrimeCompareOp::GreaterEqual;
	TestTrue(TEXT("Dist 100 >= 100"), DistTrans.ExecuteTransition(0, 0, Stores[0]));
	DistTrans.Comparison = EFluxPrimeCompareOp::LessEqual;
	TestTrue(TEXT("Dist 100 <= 100"), DistTrans.ExecuteTransition(0, 0, Stores[0]));
	DistTrans.Comparison = EFluxPrimeCompareOp::GreaterThan;
	TestFalse(TEXT("Dist 100 > 100 is false"), DistTrans.ExecuteTransition(0, 0, Stores[0]));
	DistTrans.Comparison = EFluxPrimeCompareOp::LessThan;
	TestFalse(TEXT("Dist 100 < 100 is false"), DistTrans.ExecuteTransition(0, 0, Stores[0]));

	DistTrans.Threshold = 90.0f;
	DistTrans.Comparison = EFluxPrimeCompareOp::GreaterThan;
	TestTrue(TEXT("Dist 100 > 90"), DistTrans.ExecuteTransition(0, 0, Stores[0]));
	DistTrans.Comparison = EFluxPrimeCompareOp::NotEqual;
	TestTrue(TEXT("Dist 100 != 90"), DistTrans.ExecuteTransition(0, 0, Stores[0]));

	// Out-of-bounds / inactive row returns false.
	TestFalse(TEXT("DistanceTransition returns false for inactive row 1"),
		DistTrans.ExecuteTransition(0, 1, Stores[0]));

	// 2. FFluxPrimeBoolTransition (true and false expectations).
	Bools[0].ValueBool = false;
	FFluxPrimeBoolTransition BoolTrans;
	BoolTrans.DataTagConfig.EntityDataBoolConfig =
		MakeCard14DataConfig(TagCard14DataHasTarget, FFluxPrimeWrapperBool::StaticStruct());
	BoolTrans.bExpectedValue = false;
	BoolTrans.Initialized(Stores);
	TestTrue(TEXT("BoolTransition valid"), BoolTrans.IsDataValid());
	TestTrue(TEXT("BoolTransition matches false"), BoolTrans.ExecuteTransition(0, 0, Stores[0]));
	BoolTrans.bExpectedValue = true;
	TestFalse(TEXT("BoolTransition mismatches true"), BoolTrans.ExecuteTransition(0, 0, Stores[0]));
	Bools[0].ValueBool = true;
	TestTrue(TEXT("BoolTransition matches true after flip"), BoolTrans.ExecuteTransition(0, 0, Stores[0]));

	// 3. FFluxPrimeIntThresholdTransition across Int16, Int32, Int8, Uint16 and all 6 ops.
	Int16s[0].ValueInt16 = 25;
	Int32s[0].ValueInt32 = -10;
	Int8s[0].ValueInt8 = 5;
	Uint16s[0].ValueUint16 = 40000;

	{
		FFluxPrimeIntThresholdTransition Int16Trans;
		Int16Trans.DataTagConfig.EntityDataIntConfig =
			MakeCard14DataConfig(TagCard14DataHealth, FFluxPrimeWrapperInt16::StaticStruct());
		Int16Trans.Threshold = 25;
		Int16Trans.Initialized(Stores);
		TestTrue(TEXT("Int16 transition valid"), Int16Trans.IsDataValid());

		Int16Trans.Comparison = EFluxPrimeCompareOp::Equal;
		TestTrue(TEXT("Int16 25 == 25"), Int16Trans.ExecuteTransition(0, 0, Stores[0]));
		Int16Trans.Comparison = EFluxPrimeCompareOp::NotEqual;
		TestFalse(TEXT("Int16 25 != 25 is false"), Int16Trans.ExecuteTransition(0, 0, Stores[0]));
		Int16Trans.Comparison = EFluxPrimeCompareOp::GreaterEqual;
		TestTrue(TEXT("Int16 25 >= 25"), Int16Trans.ExecuteTransition(0, 0, Stores[0]));
		Int16Trans.Comparison = EFluxPrimeCompareOp::LessEqual;
		TestTrue(TEXT("Int16 25 <= 25"), Int16Trans.ExecuteTransition(0, 0, Stores[0]));
		Int16Trans.Comparison = EFluxPrimeCompareOp::GreaterThan;
		TestFalse(TEXT("Int16 25 > 25 is false"), Int16Trans.ExecuteTransition(0, 0, Stores[0]));
		Int16Trans.Comparison = EFluxPrimeCompareOp::LessThan;
		TestFalse(TEXT("Int16 25 < 25 is false"), Int16Trans.ExecuteTransition(0, 0, Stores[0]));
	}

	{
		FFluxPrimeIntThresholdTransition Int32Trans;
		Int32Trans.DataTagConfig.EntityDataIntConfig =
			MakeCard14DataConfig(TagCard14DataCounter32, FFluxPrimeWrapperInt32::StaticStruct());
		Int32Trans.Threshold = 0;
		Int32Trans.Comparison = EFluxPrimeCompareOp::LessThan;
		Int32Trans.Initialized(Stores);
		TestTrue(TEXT("Int32 -10 < 0"), Int32Trans.ExecuteTransition(0, 0, Stores[0]));
	}

	{
		FFluxPrimeIntThresholdTransition Int8Trans;
		Int8Trans.DataTagConfig.EntityDataIntConfig =
			MakeCard14DataConfig(TagCard14DataRank8, FFluxPrimeWrapperInt8::StaticStruct());
		Int8Trans.Threshold = 3;
		Int8Trans.Comparison = EFluxPrimeCompareOp::GreaterThan;
		Int8Trans.Initialized(Stores);
		TestTrue(TEXT("Int8 5 > 3"), Int8Trans.ExecuteTransition(0, 0, Stores[0]));
	}

	{
		FFluxPrimeIntThresholdTransition Uint16Trans;
		Uint16Trans.DataTagConfig.EntityDataIntConfig =
			MakeCard14DataConfig(TagCard14DataAmmoU16, FFluxPrimeWrapperUint16::StaticStruct());
		Uint16Trans.Threshold = 35000;
		Uint16Trans.Comparison = EFluxPrimeCompareOp::GreaterEqual;
		Uint16Trans.Initialized(Stores);
		TestTrue(TEXT("Uint16 40000 >= 35000"), Uint16Trans.ExecuteTransition(0, 0, Stores[0]));
	}

	// 4. Type-safety guards reject mismatched ExpectedStructType cleanly.
	{
		FFluxPrimeStopMovementState BadStop;
		BadStop.DataTagConfig.EntityDataMaxSpeedConfig =
			MakeCard14DataConfig(TagCard14DataMaxSpeed, FFluxPrimeWrapperInt32::StaticStruct());
		AddExpectedError(TEXT("EntityDataMaxSpeedConfig must expect FFluxPrimeWrapperFloat."),
			EAutomationExpectedErrorFlags::Contains, 1);
		BadStop.Initialized(Stores);
		TestFalse(TEXT("StopMovementState rejects non-float struct type"), BadStop.IsDataValid());
		Speeds[0].ValueFloat = 123.0f;
		BadStop.ExecuteState(0.016f, 0, 0, Stores[0]);
		TestTrue(TEXT("Invalid StopMovementState skips write"), FMath::IsNearlyEqual(Speeds[0].ValueFloat, 123.0f));

		FFluxPrimeBoolTransition BadBool;
		BadBool.DataTagConfig.EntityDataBoolConfig =
			MakeCard14DataConfig(TagCard14DataHasTarget, FFluxPrimeWrapperInt32::StaticStruct());
		AddExpectedError(TEXT("EntityDataBoolConfig must expect FFluxPrimeWrapperBool."),
			EAutomationExpectedErrorFlags::Contains, 1);
		BadBool.Initialized(Stores);
		TestFalse(TEXT("BoolTransition rejects non-bool struct type"), BadBool.IsDataValid());

		FFluxPrimeIntThresholdTransition BadInt;
		BadInt.DataTagConfig.EntityDataIntConfig =
			MakeCard14DataConfig(TagCard14DataMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct());
		AddExpectedError(TEXT("EntityDataIntConfig must expect a FluxPrime integer wrapper struct."),
			EAutomationExpectedErrorFlags::Contains, 1);
		BadInt.Initialized(Stores);
		TestFalse(TEXT("IntThresholdTransition rejects non-integer struct type"), BadInt.IsDataValid());

		FFluxPrimeDistanceTransition BadDist;
		BadDist.DataTagConfig.EntityDataLocationConfig =
			MakeCard14DataConfig(TagCard14DataLocation, FFluxPrimeWrapperFloat::StaticStruct());
		BadDist.DataTagConfig.EntityDataTargetLocationConfig =
			MakeCard14DataConfig(TagCard14DataTarget, TBaseStructure<FVector>::Get());
		AddExpectedError(TEXT("Location and TargetLocation configs must expect FVector."),
			EAutomationExpectedErrorFlags::Contains, 1);
		BadDist.Initialized(Stores);
		TestFalse(TEXT("DistanceTransition rejects non-FVector struct type"), BadDist.IsDataValid());
	}

	// 5. FFluxPrimeStateMachineSystem & FFluxPrimeStateTransition null/invalid guards.
	{
		FFluxPrimeStateTransition Wrapper;
		FFluxPrimeStateTransitionContext NullWrapperCtx;
		AddExpectedError(TEXT("Core state transition wrapper cannot initialize: DataStores is null."),
			EAutomationExpectedErrorFlags::Contains, 1);
		Wrapper.Initialized(NullWrapperCtx);
		TestEqual(TEXT("Null DataStores registers 0 transitions"), Wrapper.GetRegisteredTransitionCount(), 0);
	}

	{
		FFluxPrimeStateMachineSystem Fsm;
		FFluxPrimeStateMachineSystemContext Ctx;

		AddExpectedError(TEXT("Core state machine system cannot initialize: DataStores is null."),
			EAutomationExpectedErrorFlags::Contains, 1);
		Fsm.Initialized(Ctx);
		TestFalse(TEXT("FSM invalid when DataStores null"), Fsm.IsAllDataValid);

		Ctx.DataStores = &Stores;
		AddExpectedError(TEXT("Core state machine system cannot initialize: EntityCatalog is null."),
			EAutomationExpectedErrorFlags::Contains, 1);
		Fsm.Initialized(Ctx);
		TestFalse(TEXT("FSM invalid when EntityCatalog null"), Fsm.IsAllDataValid);

		TArray<FFluxPrimeArchetypeEntityCatalog> EmptyCatalog;
		Ctx.EntityCatalog = &EmptyCatalog;
		AddExpectedError(TEXT("do not match"), EAutomationExpectedErrorFlags::Contains, 1);
		Fsm.Initialized(Ctx);
		TestFalse(TEXT("FSM invalid when catalog/store counts mismatch"), Fsm.IsAllDataValid);

		TArray<FFluxPrimeArchetypeEntityCatalog> OneCatalog;
		OneCatalog.AddDefaulted();
		Ctx.EntityCatalog = &OneCatalog;
		AddExpectedError(TEXT("GlobalStateTags is empty."), EAutomationExpectedErrorFlags::Contains, 1);
		Fsm.Initialized(Ctx);
		TestFalse(TEXT("FSM invalid when GlobalStateTags empty"), Fsm.IsAllDataValid);

		const TArray<FGameplayTag> Tags = { TagCard14StateIdle.GetTag() };
		Ctx.GlobalStateTags = Tags;
		AddExpectedError(TEXT("has no StateIdentity."), EAutomationExpectedErrorFlags::Contains, 1);
		Fsm.Initialized(Ctx);
		TestFalse(TEXT("FSM invalid when archetype has no StateIdentity"), Fsm.IsAllDataValid);

		UFluxPrimeStateConfiguration* UnregStateConfig = NewObject<UFluxPrimeStateConfiguration>(GetTransientPackage());
		UnregStateConfig->StateData.AddDefaulted_GetRef().IdentityState = TagCard14StateUnknown;
		OneCatalog[0].EntityIdentity = MakeCard14EntityConfig(GetTransientPackage(), UnregStateConfig);
		AddExpectedError(TEXT("is not registered in the global state table"), EAutomationExpectedErrorFlags::Contains, 1);
		Fsm.Initialized(Ctx);
		TestFalse(TEXT("FSM invalid when authored tag missing from GlobalStateTags"), Fsm.IsAllDataValid);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeWanderTargetSystemTest,
	"FluxPrime.Core.WanderTargetSystem.PatrolAndBoundsWander",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeWanderTargetSystemTest::RunTest(const FString& Parameters)
{
	// 1. Order class and error guards.
	{
		FFluxPrimeWanderTargetSystem Wander;
		TestEqual(TEXT("WanderTargetSystem order class is PreSimulation"),
			Wander.GetOrderClass(), EFluxPrimeOrderClass::PreSimulation);

		FFluxPrimeWanderTargetSystemContext NullCtx;
		AddExpectedError(TEXT("WANDER TARGET SYSTEM :: cannot initialize without DataStores."),
			EAutomationExpectedErrorFlags::Contains, 1);
		Wander.Initialized(NullCtx);
		TestFalse(TEXT("Null DataStores invalidates WanderTargetSystem"), Wander.IsAllDataValid);

		TArray<FFluxPrimeArchetypeDataStore> MinimalStores;
		MinimalStores.Emplace();
		MinimalStores[0].SetTotalEntityCount(2);
		FFluxPrimeWanderTargetSystemContext BadTypeCtx;
		BadTypeCtx.DataStores = &MinimalStores;
		Wander.DataTagConfig.EntityDataLocationConfig =
			MakeCard14DataConfig(TagCard14DataLocation, FFluxPrimeWrapperFloat::StaticStruct());
		Wander.DataTagConfig.EntityDataTargetLocationConfig =
			MakeCard14DataConfig(TagCard14DataTarget, TBaseStructure<FVector>::Get());
		AddExpectedError(TEXT("Location and TargetLocation configs must expect FVector."),
			EAutomationExpectedErrorFlags::Contains, 1);
		Wander.Initialized(BadTypeCtx);
		TestFalse(TEXT("Mismatched struct type invalidates WanderTargetSystem"), Wander.IsAllDataValid);
	}

	// 2. Patrol waypoint cycling with optional RequestNeedReplan flag and inactive-row protection.
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		Stores.Emplace();
		Stores[0].SetTotalEntityCount(3);
		Stores[0].SetActiveEntityCount(2);
		Stores[0].AddBuffer(TagCard14DataLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 3);
		Stores[0].AddBuffer(TagCard14DataTarget, TBaseStructure<FVector>::Get(), sizeof(FVector), 3);
		Stores[0].AddBuffer(TagCard14DataNeedReplan, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), 3);

		int16 LocID = INDEX_NONE;
		int16 TargetID = INDEX_NONE;
		int16 ReplanID = INDEX_NONE;
		TestTrue(TEXT("Loc resolves"), Stores[0].TryResolveTag(TagCard14DataLocation, TBaseStructure<FVector>::Get(), LocID));
		TestTrue(TEXT("Target resolves"), Stores[0].TryResolveTag(TagCard14DataTarget, TBaseStructure<FVector>::Get(), TargetID));
		TestTrue(TEXT("Replan resolves"), Stores[0].TryResolveTag(TagCard14DataNeedReplan, FFluxPrimeWrapperBool::StaticStruct(), ReplanID));

		auto* Locs = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(LocID));
		auto* Targets = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(TargetID));
		auto* Replans = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(ReplanID));

		Locs[0] = FVector(0.0, 0.0, 10.0);
		Locs[1] = FVector(1000.0, 1000.0, 20.0);
		Targets[2] = FVector(777.0, 777.0, 777.0); // inactive sentinel
		Replans[2].ValueBool = false;

		const FVector Wp0(300.0, 0.0, 0.0);
		const FVector Wp1(300.0, 400.0, 0.0);
		const FVector Wp2(0.0, 400.0, 0.0);

		FFluxPrimeWanderTargetSystem PatrolSys;
		PatrolSys.DataTagConfig.EntityDataLocationConfig =
			MakeCard14DataConfig(TagCard14DataLocation, TBaseStructure<FVector>::Get());
		PatrolSys.DataTagConfig.EntityDataTargetLocationConfig =
			MakeCard14DataConfig(TagCard14DataTarget, TBaseStructure<FVector>::Get());
		PatrolSys.DataTagConfig.EntityDataRequestNeedReplanConfig =
			MakeCard14DataConfig(TagCard14DataNeedReplan, FFluxPrimeWrapperBool::StaticStruct());
		PatrolSys.AcceptanceRadius = 50.0f;
		PatrolSys.PatrolWaypoints = { Wp0, Wp1, Wp2 };

		FFluxPrimeWanderTargetSystemContext Ctx;
		Ctx.DataStores = &Stores;
		PatrolSys.Initialized(Ctx);
		TestTrue(TEXT("Patrol WanderTargetSystem initialized cleanly"), PatrolSys.IsAllDataValid);

		// Tick 1: uninitialized rows receive Wp0 and RequestNeedReplan = true.
		PatrolSys.ExecuteSystem(0.016f, Stores);
		TestTrue(TEXT("Tick 1: Entity 0 assigned Wp0"), Targets[0].Equals(Wp0, KINDA_SMALL_NUMBER));
		TestTrue(TEXT("Tick 1: Entity 0 RequestNeedReplan set"), Replans[0].ValueBool);
		TestTrue(TEXT("Tick 1: Entity 1 assigned Wp0"), Targets[1].Equals(Wp0, KINDA_SMALL_NUMBER));
		TestTrue(TEXT("Tick 1: Inactive row 2 target untouched"), Targets[2].Equals(FVector(777.0, 777.0, 777.0), KINDA_SMALL_NUMBER));
		TestFalse(TEXT("Tick 1: Inactive row 2 replan untouched"), Replans[2].ValueBool);

		// Tick 2: clear replan flag; entity 0 still far from Wp0 -> stays on Wp0 without re-triggering replan.
		Replans[0].ValueBool = false;
		PatrolSys.ExecuteSystem(0.016f, Stores);
		TestTrue(TEXT("Tick 2: Entity 0 keeps Wp0 while outside AcceptanceRadius"), Targets[0].Equals(Wp0, KINDA_SMALL_NUMBER));
		TestFalse(TEXT("Tick 2: Entity 0 RequestNeedReplan stays false"), Replans[0].ValueBool);

		// Tick 3: move Entity 0 within AcceptanceRadius (2D, with large Z offset) -> advances to Wp1.
		Locs[0] = FVector(280.0, 10.0, 500.0);
		PatrolSys.ExecuteSystem(0.016f, Stores);
		TestTrue(TEXT("Tick 3: Entity 0 advanced to Wp1"), Targets[0].Equals(Wp1, KINDA_SMALL_NUMBER));
		TestTrue(TEXT("Tick 3: Entity 0 RequestNeedReplan re-triggered"), Replans[0].ValueBool);

		// Tick 4: arrive at Wp1 -> advance to Wp2.
		Locs[0] = Wp1;
		Replans[0].ValueBool = false;
		PatrolSys.ExecuteSystem(0.016f, Stores);
		TestTrue(TEXT("Tick 4: Entity 0 advanced to Wp2"), Targets[0].Equals(Wp2, KINDA_SMALL_NUMBER));
		TestTrue(TEXT("Tick 4: Replan triggered on Wp2"), Replans[0].ValueBool);

		// Tick 5: arrive at Wp2 -> wrap around to Wp0.
		Locs[0] = Wp2;
		PatrolSys.ExecuteSystem(0.016f, Stores);
		TestTrue(TEXT("Tick 5: Entity 0 wrapped back to Wp0"), Targets[0].Equals(Wp0, KINDA_SMALL_NUMBER));

		// Compaction/despawn + respawn into vacated row 1 resets waypoint cursor to Wp0.
		Stores[0].SetActiveEntityCount(1);
		PatrolSys.ExecuteSystem(0.016f, Stores);
		Targets[1] = FVector(999.0, 999.0, 0.0);
		Stores[0].SetActiveEntityCount(2);
		PatrolSys.ExecuteSystem(0.016f, Stores);
		TestTrue(TEXT("Respawned row 1 re-initialized cleanly to Wp0"), Targets[1].Equals(Wp0, KINDA_SMALL_NUMBER));
	}

	// 3. Deterministic bounds wander (no optional RequestNeedReplan column, initialized via FFluxPrimeSystemsModule).
	{
		auto RunBoundsWanderTrial = [this](const int32 Seed, TArray<FVector>& OutRecordedTargets) -> bool
		{
			TArray<FFluxPrimeArchetypeDataStore> Stores;
			Stores.Emplace();
			Stores[0].SetTotalEntityCount(2);
			Stores[0].SetActiveEntityCount(2);
			Stores[0].AddBuffer(TagCard14DataLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);
			Stores[0].AddBuffer(TagCard14DataTarget, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);

			int16 LocID = INDEX_NONE;
			int16 TargetID = INDEX_NONE;
			if (!Stores[0].TryResolveTag(TagCard14DataLocation, TBaseStructure<FVector>::Get(), LocID) ||
				!Stores[0].TryResolveTag(TagCard14DataTarget, TBaseStructure<FVector>::Get(), TargetID))
			{
				return false;
			}

			auto* Locs = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(LocID));
			auto* Targets = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(TargetID));
			Locs[0] = FVector(100.0, 200.0, 42.0);
			Locs[1] = FVector(150.0, 250.0, 84.0);

			UFluxPrimeSystemsConfiguration* SystemsConfig =
				NewObject<UFluxPrimeSystemsConfiguration>(GetTransientPackage());
			{
				FInstancedStruct WanderFrag = FInstancedStruct::Make<FFluxPrimeWanderTargetSystem>();
				auto& Wander = WanderFrag.GetMutable<FFluxPrimeWanderTargetSystem>();
				Wander.DataTagConfig.EntityDataLocationConfig =
					MakeCard14DataConfig(TagCard14DataLocation, TBaseStructure<FVector>::Get());
				Wander.DataTagConfig.EntityDataTargetLocationConfig =
					MakeCard14DataConfig(TagCard14DataTarget, TBaseStructure<FVector>::Get());
				// Deliberately leave EntityDataRequestNeedReplanConfig empty (optional).
				Wander.AcceptanceRadius = 40.0f;
				Wander.WanderBoundsOrigin = FVector(100.0, 200.0, 0.0);
				Wander.WanderBoundsExtent = FVector(400.0, 300.0, 0.0);
				Wander.bUseNavMeshWhenAvailable = false;
				Wander.RandomSeed = Seed;
				SystemsConfig->SystemFragments.Add(MoveTemp(WanderFrag));
			}

			FFluxPrimeSystemsModule Module;
			Module.SetSystemsConfiguration(SystemsConfig);

			FFluxPrimeSystemInitContext InitCtx;
			InitCtx.DataStores = &Stores;
			InitCtx.bHasAuthority = true;
			Module.InitializeSystems(InitCtx);

			if (!Module.IsAllDataValid || Module.HasFailedSystemInit())
			{
				return false;
			}

			// Tick 1: assign initial bounds targets.
			Module.ExecuteModule(0.016f, Stores);
			const FVector FirstTarget0 = Targets[0];
			const FVector FirstTarget1 = Targets[1];
			OutRecordedTargets.Add(FirstTarget0);
			OutRecordedTargets.Add(FirstTarget1);

			// Verify strict bounds & preserved Z.
			auto IsInBounds = [](const FVector& Point, const double ExpectedZ)
			{
				return Point.X >= -300.0 && Point.X <= 500.0
					&& Point.Y >= -100.0 && Point.Y <= 500.0
					&& FMath::IsNearlyEqual(Point.Z, ExpectedZ);
			};

			TestTrue(TEXT("Bounds wander target 0 inside bounds and preserves Z"), IsInBounds(FirstTarget0, 42.0));
			TestTrue(TEXT("Bounds wander target 1 inside bounds and preserves Z"), IsInBounds(FirstTarget1, 84.0));
			TestTrue(TEXT("Bounds wander target 0 outside AcceptanceRadius"),
				FVector::Dist2D(Locs[0], FirstTarget0) > 40.0);

			// Arrive at FirstTarget0 -> must pick a new target inside bounds.
			Locs[0] = FirstTarget0;
			Module.ExecuteModule(0.016f, Stores);
			const FVector SecondTarget0 = Targets[0];
			OutRecordedTargets.Add(SecondTarget0);
			TestTrue(TEXT("Second bounds wander target 0 inside bounds"), IsInBounds(SecondTarget0, 42.0));
			TestFalse(TEXT("Second bounds wander target 0 differs from arrival point"),
				SecondTarget0.Equals(FirstTarget0, 1.0));

			return true;
		};

		TArray<FVector> RunA;
		TArray<FVector> RunB;
		TArray<FVector> RunDifferentSeed;
		TestTrue(TEXT("Deterministic bounds wander run A succeeded"), RunBoundsWanderTrial(4242, RunA));
		TestTrue(TEXT("Deterministic bounds wander run B succeeded"), RunBoundsWanderTrial(4242, RunB));
		TestTrue(TEXT("Different-seed bounds wander run succeeded"), RunBoundsWanderTrial(9001, RunDifferentSeed));

		TestEqual(TEXT("Run A and Run B recorded same target count"), RunA.Num(), RunB.Num());
		for (int32 Index = 0; Index < FMath::Min(RunA.Num(), RunB.Num()); ++Index)
		{
			TestTrue(FString::Printf(TEXT("Deterministic target[%d] matches across identical seeds"), Index),
				RunA[Index].Equals(RunB[Index], KINDA_SMALL_NUMBER));
		}

		if (RunA.Num() > 0 && RunDifferentSeed.Num() > 0)
		{
			TestFalse(TEXT("Different seeds produce different initial targets"),
				RunA[0].Equals(RunDifferentSeed[0], KINDA_SMALL_NUMBER));
		}
	}

	// 4. Radial wander fallback when WanderBoundsExtent is zero.
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		Stores.Emplace();
		Stores[0].SetTotalEntityCount(1);
		Stores[0].SetActiveEntityCount(1);
		Stores[0].AddBuffer(TagCard14DataLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 1);
		Stores[0].AddBuffer(TagCard14DataTarget, TBaseStructure<FVector>::Get(), sizeof(FVector), 1);

		int16 LocID = INDEX_NONE;
		int16 TargetID = INDEX_NONE;
		TestTrue(TEXT("Loc resolves"), Stores[0].TryResolveTag(TagCard14DataLocation, TBaseStructure<FVector>::Get(), LocID));
		TestTrue(TEXT("Target resolves"), Stores[0].TryResolveTag(TagCard14DataTarget, TBaseStructure<FVector>::Get(), TargetID));

		auto* Locs = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(LocID));
		auto* Targets = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(TargetID));
		Locs[0] = FVector(500.0, -250.0, 15.0);

		FFluxPrimeWanderTargetSystem RadialSys;
		RadialSys.DataTagConfig.EntityDataLocationConfig =
			MakeCard14DataConfig(TagCard14DataLocation, TBaseStructure<FVector>::Get());
		RadialSys.DataTagConfig.EntityDataTargetLocationConfig =
			MakeCard14DataConfig(TagCard14DataTarget, TBaseStructure<FVector>::Get());
		RadialSys.AcceptanceRadius = 25.0f;
		RadialSys.WanderBoundsExtent = FVector::ZeroVector;
		RadialSys.WanderRadius = 250.0f;
		RadialSys.bUseNavMeshWhenAvailable = false;
		RadialSys.RandomSeed = 77;

		FFluxPrimeWanderTargetSystemContext Ctx;
		Ctx.DataStores = &Stores;
		RadialSys.Initialized(Ctx);
		TestTrue(TEXT("Radial fallback WanderTargetSystem valid"), RadialSys.IsAllDataValid);

		RadialSys.ExecuteSystem(0.016f, Stores);
		const double Dist = FVector::Dist2D(Locs[0], Targets[0]);
		TestTrue(TEXT("Radial target within WanderRadius"), Dist <= 250.0 + KINDA_SMALL_NUMBER);
		TestTrue(TEXT("Radial target preserves Z"), FMath::IsNearlyEqual(Targets[0].Z, 15.0));
	}

	return true;
}

#endif
