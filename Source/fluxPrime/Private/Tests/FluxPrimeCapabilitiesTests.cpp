// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseState.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "NativeGameplayTags.h"

// Registered at module load, so they are valid regardless of project tag config.
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagStateIdle, "FluxPrime.Test.State.Idle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagStateWalk, "FluxPrime.Test.State.Walk");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagNotifyHit, "FluxPrime.Test.Notify.Hit");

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

	FluxPrimeCapabilities::AddNotifyTag(Snapshot, Notify, TEXT("N0"));
	FluxPrimeCapabilities::AddNotifyTag(Snapshot, Notify, TEXT("N1"));
	TestEqual(TEXT("Notify tag stored once"), Snapshot.NotifyTags.Num(), 1);
	TestEqual(TEXT("Notify duplicate recorded"), Snapshot.DuplicateNotifyTags.Num(), 1);

	TestEqual(TEXT("Invalid state tag rejected"),
		FluxPrimeCapabilities::AddStateTag(Snapshot, FGameplayTag(), TEXT("Bad")), INDEX_NONE);
	TestEqual(TEXT("Invalid field recorded"), Snapshot.InvalidTagFields.Num(), 1);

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

#endif
