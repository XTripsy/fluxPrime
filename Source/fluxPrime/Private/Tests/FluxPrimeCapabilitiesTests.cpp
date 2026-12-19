// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Core/FluxPrimeBaseController.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Systems/FluxPrimeSnapshotSystem.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseState.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateMachineSystem.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Generics/Systems/Ability/FluxPrimeBaseAbility.h"
#include "Generics/Systems/Ability/FluxPrimeBaseAbilitySystem.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Generics/Systems/Animation/FluxPrimeBaseAnimationNotifySystem.h"
#include "Generics/Systems/Animation/FluxPrimeNotifyBase.h"
#include "Generics/Systems/FluxPrimeBoidsSystem.h"
#include "Generics/Systems/FluxPrimeHealthSystem.h"
#include "Generics/Systems/FluxPrimeRaycastSystem.h"
#include "Generics/Systems/FluxPrimeRenderSystem.h"
#include "Generics/Systems/FluxPrimeVisualInterpolationSystem.h"
#include "Generics/Systems/Navigation/FluxPrimeNavigationSystem.h"
#include "NativeGameplayTags.h"
#include "UObject/UnrealType.h"

// Registered at module load, so they are valid regardless of project tag config.
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagStateIdle, "FluxPrime.Test.State.Idle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagStateWalk, "FluxPrime.Test.State.Walk");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagNotifyHit, "FluxPrime.Test.Notify.Hit");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagRayLoc, "FluxPrime.Test.Raycast.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagRayCell, "FluxPrime.Test.Raycast.Cell");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagRayAlive, "FluxPrime.Test.Raycast.Alive");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagNotifyReq, "FluxPrime.Test.CoreNotify.Request");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagRenderLoc, "FluxPrime.Test.Render.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagRenderRot, "FluxPrime.Test.Render.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagRenderId, "FluxPrime.Test.Render.Id");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCapabilityTagSnapshotTest,
	"FluxPrime.Framework.Capabilities.GlobalTagOrdering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeCapabilityTagSnapshotTest::RunTest(const FString& Parameters)
{
	const FGameplayTag Idle = TagStateIdle;
	const FGameplayTag Walk = TagStateWalk;
	const FGameplayTag Notify = TagNotifyHit;

	FFluxPrimeGlobalTagSnapshot Snapshot;
	TestEqual(TEXT("First state id is zero"), FluxPrimeCapabilities::AddStateTag(Snapshot, Idle, TEXT("A")), 0);
	TestEqual(TEXT("Second state id is one"), FluxPrimeCapabilities::AddStateTag(Snapshot, Walk, TEXT("B")), 1);
	TestEqual(TEXT("Duplicate keeps the first id"), FluxPrimeCapabilities::AddStateTag(Snapshot, Idle, TEXT("C")), 0);
	TestEqual(TEXT("Duplicate is recorded once"), Snapshot.DuplicateStateTags.Num(), 1);

	const FGameplayTag SecondNotify = TagNotifyReq;
	const FString InvalidField = TEXT("DataAnimations[0].Variants[1].Notifies[0].AnimationNotifyTag");
	FluxPrimeCapabilities::AddNotifyTag(Snapshot, Notify, TEXT("First clip"));
	FluxPrimeCapabilities::AddNotifyTag(Snapshot, FGameplayTag(), InvalidField);
	FluxPrimeCapabilities::AddNotifyTag(Snapshot, SecondNotify, TEXT("Second clip"));
	FluxPrimeCapabilities::AddNotifyTag(Snapshot, SecondNotify, TEXT("Repeated in second clip"));
	FluxPrimeCapabilities::AddNotifyTag(Snapshot, Notify, TEXT("Next archetype"));
	const TArray<FGameplayTag> FirstSeen = { Notify, SecondNotify };
	const TArray<FGameplayTag> Repeats = { SecondNotify, Notify };
	TestTrue(TEXT("Invalid and repeated events leave first-seen IDs intact"), Snapshot.NotifyTags == FirstSeen);
	TestTrue(TEXT("Repeated tags retain encounter order"), Snapshot.DuplicateNotifyTags == Repeats);
	TestTrue(TEXT("Invalid notify retains its nested field"), Snapshot.InvalidTagFields.Contains(InvalidField));

	TestEqual(TEXT("Invalid state tag rejected"),
		FluxPrimeCapabilities::AddStateTag(Snapshot, FGameplayTag(), TEXT("Bad")), INDEX_NONE);
	TestEqual(TEXT("Invalid state and notify fields recorded"), Snapshot.InvalidTagFields.Num(), 2);

	TestTrue(TEXT("Two state tags recorded"), Snapshot.StateTags.Num() == 2);
	TestTrue(TEXT("State ordering preserved"), Snapshot.StateTags.Num() > 0 && Snapshot.StateTags[0] == Idle);
	TestTrue(TEXT("State ordering preserved"), Snapshot.StateTags.Num() > 1 && Snapshot.StateTags[1] == Walk);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNeutralModuleRoleTest,
	"FluxPrime.Framework.Capabilities.NeutralModuleDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeNeutralModuleRoleTest::RunTest(const FString& Parameters)
{
	FFluxPrimeBaseModule NeutralModule;
	TestTrue(TEXT("Neutral role"), NeutralModule.GetModuleRole() == EFluxPrimeModuleRole::Other);
	TestTrue(TEXT("Neutral domain"), NeutralModule.GetDomainName().IsNone());
	TestNull(TEXT("Neutral systems config"), NeutralModule.GetSystemsConfiguration());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRegistryOwnerTest,
	"FluxPrime.Framework.Capabilities.OwnerScopedRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeRegistryOwnerTest::RunTest(const FString& Parameters)
{
	FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();
	const FName Domain(TEXT("TestDomain"));
	const FName Owner(TEXT("TestOwner"));
	const FName OtherDomain(TEXT("SurvivorDomain"));
	const FName OtherOwner(TEXT("SurvivorOwner"));

	FFluxPrimeRegisteredStateType Survivor;
	Survivor.OwnerModule = OtherOwner;
	Survivor.DomainName = OtherDomain;
	Survivor.GetStruct = &FFluxPrimeBaseState::StaticStruct;
	Registry.RegisterState(Survivor);

	FFluxPrimeRegisteredStateType Entry;
	Entry.OwnerModule = Owner;
	Entry.DomainName = Domain;
	Entry.GetStruct = &FFluxPrimeBaseState::StaticStruct;

	const uint64 Before = Registry.GetRevision();
	Registry.RegisterState(Entry);
	TestTrue(TEXT("State registered for test domain"),
		Registry.IsStateRegistered(Domain, FFluxPrimeBaseState::StaticStruct()));
	TestTrue(TEXT("Revision advances on registration"), Registry.GetRevision() > Before);

	const uint64 AfterRegister = Registry.GetRevision();
	Registry.RegisterState(Entry);
	TestEqual(TEXT("Re-registration by same owner is idempotent"),
		Registry.GetRevision(), AfterRegister);

	Registry.UnregisterOwner(Owner);
	TestFalse(TEXT("Owner removal removes the state"),
		Registry.IsStateRegistered(Domain, FFluxPrimeBaseState::StaticStruct()));
	TestTrue(TEXT("Unrelated owner registrations survive removal"),
		Registry.IsStateRegistered(OtherDomain, FFluxPrimeBaseState::StaticStruct()));

	Registry.UnregisterOwner(OtherOwner);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePhase1OrderingAndLimitsTest,
	"FluxPrime.Framework.Capabilities.OrderingTiersAndLimits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimePhase1OrderingAndLimitsTest::RunTest(const FString& Parameters)
{
	const FFluxPrimeDomainLimits DefaultLimits;
	TestEqual(TEXT("Default MaxGlobalStates matches int8 carrier limit"),
		DefaultLimits.MaxGlobalStates, FluxPrimeMaxGlobalStateCount);
	TestEqual(TEXT("int8 carrier limit is 128"), DefaultLimits.MaxGlobalStates, 128);

	TestTrue(TEXT("Navigation precedes Boids"),
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Navigation) <
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Boids));
	TestTrue(TEXT("Boids precedes Health"),
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Boids) <
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Health));
	TestTrue(TEXT("Health precedes StateMachine"),
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Health) <
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::StateMachine));
	TestTrue(TEXT("StateMachine precedes Prerequisite"),
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::StateMachine) <
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Prerequisite));
	TestEqual(TEXT("Prerequisite has rank five"),
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Prerequisite), 5);
	TestTrue(TEXT("Prerequisite precedes Animation"),
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Prerequisite) <
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Animation));
	TestTrue(TEXT("Animation must publish the chosen clip before Snapshot"),
		FluxPrimeCapabilities::MustRunBeforeSnapshot(EFluxPrimeOrderClass::Animation));
	TestTrue(TEXT("Animation precedes Notify"),
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Animation) <
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Notify));
	TestTrue(TEXT("Notify precedes Ability"),
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Notify) <
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Ability));
	TestTrue(TEXT("Ability precedes Compact"),
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Ability) <
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Compact));
	TestTrue(TEXT("Compact precedes Snapshot"),
		FluxPrimeCapabilities::MustRunBeforeSnapshot(EFluxPrimeOrderClass::Compact));
	TestTrue(TEXT("Snapshot precedes Interpolation"),
		FluxPrimeCapabilities::MustRunBeforeInterpolation(EFluxPrimeOrderClass::Snapshot));
	TestTrue(TEXT("Interpolation precedes Render"),
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Interpolation) <
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Render));

	TestTrue(TEXT("Navigation system order class"),
		FFluxPrimeNavigationSystem().GetOrderClass() == EFluxPrimeOrderClass::Navigation);
	TestTrue(TEXT("Boids system order class"),
		FFluxPrimeBoidsSystem().GetOrderClass() == EFluxPrimeOrderClass::Boids);
	TestTrue(TEXT("Health system order class"),
		FFluxPrimeHealthSystem().GetOrderClass() == EFluxPrimeOrderClass::Health);
	TestTrue(TEXT("StateMachine system order class"),
		FFluxPrimeBaseStateMachineSystem().GetOrderClass() == EFluxPrimeOrderClass::StateMachine);
	TestTrue(TEXT("Animation system order class"),
		FFluxPrimeAnimationSystem().GetOrderClass() == EFluxPrimeOrderClass::Animation);
	TestTrue(TEXT("Notify system order class"),
		FFluxPrimeBaseAnimationNotifySystem().GetOrderClass() == EFluxPrimeOrderClass::Notify);
	TestTrue(TEXT("Ability system order class"),
		FFluxPrimeBaseAbilitySystem().GetOrderClass() == EFluxPrimeOrderClass::Ability);

	const AFluxPrimeBaseController* ControllerCDO = GetDefault<AFluxPrimeBaseController>();
	TestNotNull(TEXT("BaseController CDO exists"), ControllerCDO);
	if (ControllerCDO)
	{
		TestTrue(TEXT("BaseController sets bAlwaysRelevant"), ControllerCDO->bAlwaysRelevant);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRaycastEndCellAndAliveFilterTest,
	"FluxPrime.Generics.Raycast.EndCellAndConditionAlive",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeRaycastEndCellAndAliveFilterTest::RunTest(const FString& Parameters)
{
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	Stores[0].SetTotalEntityCount(2);
	Stores[0].SetActiveEntityCount(2);
	Stores[0].AddBuffer(TagRayLoc, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);
	Stores[0].AddBuffer(TagRayCell, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 2);
	Stores[0].AddBuffer(TagRayAlive, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), 2);

	FVector* Locations = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TagRayLoc)));
	FFluxPrimeWrapperBool* Alive = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TagRayAlive)));

	// Entity 0 is dead in the start cell; Entity 1 is alive just across the next cell boundary at X=110.
	Locations[0] = FVector(50.0f, 10.0f, 0.0f);
	Locations[1] = FVector(110.0f, 10.0f, 0.0f);
	Alive[0].ValueBool = false;
	Alive[1].ValueBool = true;

	FFluxPrimeRaycastSystem Raycast;
	Raycast.RaycastHitRadius = 25.0f;
	Raycast.DataTagConfig.EntityDataLocationConfig.EntityDataTag = TagRayLoc;
	Raycast.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	Raycast.DataTagConfig.EntityDataConditionAliveConfig.EntityDataTag = TagRayAlive;
	Raycast.DataTagConfig.EntityDataConditionAliveConfig.ExpectedStructType = FFluxPrimeWrapperBool::StaticStruct();

	FSpatialGridSystemDataTagConfig* GridConfig = FindFProperty<FStructProperty>(
		FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("DataTagConfig"))
		->ContainerPtrToValuePtr<FSpatialGridSystemDataTagConfig>(&Raycast.SpatialGridSystems);
	GridConfig->EntityDataLocationConfig.EntityDataTag = TagRayLoc;
	GridConfig->EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	GridConfig->EntityDataCellIdConfig.EntityDataTag = TagRayCell;
	GridConfig->EntityDataCellIdConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();

	Raycast.Initialized(Stores);

	int32 HitType = INDEX_NONE;
	int32 HitIndex = INDEX_NONE;
	// Start at X=40 (cell 100), end at X=110 (cell 101): distance 70 with halfCellSize 50 requires i == stepCount to visit endRay's cell.
	Raycast.ShootRay(Stores, FVector(40.0f, 10.0f, 0.0f), FVector(110.0f, 10.0f, 0.0f), HitType, HitIndex);
	TestEqual(TEXT("Raycast skips dead entity 0 and reaches endRay cell entity 1"), HitType, 0);
	TestEqual(TEXT("Raycast hits alive entity 1 in endRay cell"), HitIndex, 1);

	// Zero CellSize guard must fail safely without division by zero.
	FindFProperty<FFloatProperty>(FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("CellSize"))
		->SetPropertyValue_InContainer(&Raycast.SpatialGridSystems, 0.0f);
	Raycast.ShootRay(Stores, FVector(40.0f, 10.0f, 0.0f), FVector(110.0f, 10.0f, 0.0f), HitType, HitIndex);
	TestEqual(TEXT("Invalid CellSize returns INDEX_NONE"), HitIndex, INDEX_NONE);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifyRenderAndFragmentHooksTest,
	"FluxPrime.Framework.Capabilities.NotifyRenderAndFragmentHooks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeNotifyRenderAndFragmentHooksTest::RunTest(const FString& Parameters)
{
	// 1. Fragment base virtual hooks compile and dispatch cleanly.
	FFluxPrimeConfigurationView View;
	TArray<FFluxPrimeDataConsumer> Consumers;
	TArray<FFluxPrimeConfigDiagnostic> Diagnostics;

	FFluxPrimeBaseState BaseState;
	BaseState.GetDataConsumers(Consumers);
	BaseState.ValidateConfiguration(View, Diagnostics);

	FFluxPrimeBaseTransition BaseTransition;
	BaseTransition.GetDataConsumers(Consumers);
	BaseTransition.ValidateConfiguration(View, Diagnostics);

	FFluxPrimeNotifyBase BaseNotify;
	BaseNotify.GetDataConsumers(Consumers);
	BaseNotify.ValidateConfiguration(View, Diagnostics);

	FFluxPrimeBaseAbility BaseAbility;
	BaseAbility.GetDataConsumers(Consumers);
	BaseAbility.ValidateConfiguration(View, Diagnostics);

	TestEqual(TEXT("Default fragment hooks emit no consumers"), Consumers.Num(), 0);
	TestEqual(TEXT("Default fragment hooks emit no diagnostics"), Diagnostics.Num(), 0);

	// 2. RenderSystem resets IsAllDataValid on re-init and resolves EntityDataIdID.
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	Stores[0].SetTotalEntityCount(1);
	Stores[0].SetActiveEntityCount(1);
	Stores[0].AddBuffer(TagRenderLoc, TBaseStructure<FVector>::Get(), sizeof(FVector), 1);
	Stores[0].AddBuffer(TagRenderRot, TBaseStructure<FRotator>::Get(), sizeof(FRotator), 1);
	Stores[0].AddBuffer(TagRenderId, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), 1);
	Stores[0].AddBuffer(TagNotifyReq, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 1);

	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;
	Components.Add(NewObject<UInstancedStaticMeshComponent>());
	Components[0]->AddInstance(FTransform::Identity);
	TArray<uint16> Totals = { 1 };

	FFluxPrimeRenderSystem RenderSystem;
	RenderSystem.IsAllDataValid = false;
	RenderSystem.DataTagConfig.EntityDataLocationConfig.EntityDataTag = TagRenderLoc;
	RenderSystem.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	RenderSystem.DataTagConfig.EntityDataRotationConfig.EntityDataTag = TagRenderRot;
	RenderSystem.DataTagConfig.EntityDataRotationConfig.ExpectedStructType = TBaseStructure<FRotator>::Get();
	RenderSystem.DataTagConfig.EntityDataIdConfig.EntityDataTag = TagRenderId;
	RenderSystem.DataTagConfig.EntityDataIdConfig.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();

	FFluxPrimeRenderSystemsContext RenderContext;
	RenderContext.componentsISMC = &Components;
	RenderContext.catalogTotal = &Totals;
	RenderContext.dataStores = &Stores;
	RenderSystem.Initialized(RenderContext);

	TestTrue(TEXT("RenderSystem resets IsAllDataValid on Initialized"), RenderSystem.IsAllDataValid);
	TestEqual(TEXT("RenderSystem initializes EntityDataIdID"), RenderSystem.EntityDataIdID.Num(), 1);
	TestTrue(TEXT("RenderSystem resolves EntityDataIdID"), RenderSystem.EntityDataIdID[0] != INDEX_NONE);
	RenderSystem.ExecuteSystem(0.016f, Stores);

	return true;
}

#endif
