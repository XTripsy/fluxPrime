#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "FluxPrimeStateMachineTestTypes.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TagRegistryInitIdle, "FluxPrime.Test.Registry.State.Idle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagRegistryInitWalk, "FluxPrime.Test.Registry.State.Walk");

/** Registration exactly as a user domain would write it; must be visible without touching fluxPrimeEditor. */
FLUXPRIME_REGISTER_STATE(RegistryTest, FFluxPrimeRegistryTestState);
FLUXPRIME_REGISTER_TRANSITION(RegistryTest, FFluxPrimeRegistryTestTransition);

namespace
{
const FName TestDomain(TEXT("RegistryTest"));
const FName OtherDomain(TEXT("OtherRegistryTest"));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRegistryCustomDomainTest,
	"FluxPrime.StateMachine.Registry.CustomTypeVisibleToItsDomainOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeRegistryCustomDomainTest::RunTest(const FString& Parameters)
{
	const FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();

	TestTrue(TEXT("Custom state is visible in its own domain"),
		Registry.GetRegisteredStateStructs(TestDomain).Contains(FFluxPrimeRegistryTestState::StaticStruct()));
	TestTrue(TEXT("Custom transition is visible in its own domain"),
		Registry.GetRegisteredTransitionStructs(TestDomain).Contains(FFluxPrimeRegistryTestTransition::StaticStruct()));

	TestFalse(TEXT("Custom state does not leak into another domain"),
		Registry.GetRegisteredStateStructs(OtherDomain).Contains(FFluxPrimeRegistryTestState::StaticStruct()));

	TestTrue(TEXT("Registered custom state resolves"),
		Registry.IsStateRegistered(TestDomain, FFluxPrimeRegistryTestState::StaticStruct()));
	TestFalse(TEXT("Unregistered custom state does not resolve in another domain"),
		Registry.IsStateRegistered(OtherDomain, FFluxPrimeRegistryTestState::StaticStruct()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRegistryAutoOwnershipTest,
	"FluxPrime.StateMachine.Registry.AutoOwnershipAndUnregister",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeRegistryAutoOwnershipTest::RunTest(const FString& Parameters)
{
	FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();
	const FName ExpectedModuleOwner(TEXT("fluxPrime"));

	TestEqual(TEXT("Default owner macro resolves to current UE_MODULE_NAME"),
		FLUXPRIME_DEFAULT_OWNER_MODULE, ExpectedModuleOwner);

	const FFluxPrimeRegisteredStateType* StateEntry = Registry.FindState(FFluxPrimeRegistryTestState::StaticStruct());
	if (TestNotNull(TEXT("Macro-registered state is present"), StateEntry))
	{
		TestEqual(TEXT("FLUXPRIME_REGISTER_STATE auto-assigns UE_MODULE_NAME owner"),
			StateEntry->OwnerModule, ExpectedModuleOwner);
	}

	const FFluxPrimeRegisteredTransitionType* TransitionEntry =
		Registry.FindTransition(FFluxPrimeRegistryTestTransition::StaticStruct());
	if (TestNotNull(TEXT("Macro-registered transition is present"), TransitionEntry))
	{
		TestEqual(TEXT("FLUXPRIME_REGISTER_TRANSITION auto-assigns UE_MODULE_NAME owner"),
			TransitionEntry->OwnerModule, ExpectedModuleOwner);
	}

	// Compile-check all remaining primary macro variants without mutating the global registry.
	const bool bExecuteCompileCheck = false;
	if (bExecuteCompileCheck)
	{
		auto DummyStateInit = [](FInstancedStruct&, const FFluxPrimeStateInitContext&) {};
		auto DummyTransitionInit = [](FInstancedStruct&, TArray<FFluxPrimeArchetypeDataStore>&) {};
		auto DummyWrapperInit = [](FInstancedStruct&, const FFluxPrimeTransitionInitContext&) {};
		{ FLUXPRIME_REGISTER_STATE_INIT(CompileOnlyDomain, FFluxPrimeBaseState, DummyStateInit); }
		{ FLUXPRIME_REGISTER_TRANSITION_INIT(CompileOnlyDomain, FFluxPrimeBaseTransition, DummyTransitionInit); }
		{ FLUXPRIME_REGISTER_TRANSITION_WRAPPER(CompileOnlyDomain, FFluxPrimeBaseStateTransition); }
		{ FLUXPRIME_REGISTER_TRANSITION_WRAPPER_INIT(CompileOnlyDomain, FFluxPrimeBaseStateTransition, DummyWrapperInit); }
		{ FLUXPRIME_REGISTER_TRANSITION_WRAPPER_DEFAULT(CompileOnlyDomain, FFluxPrimeBaseStateTransition, DummyWrapperInit); }
	}

	const FName OwnerA(TEXT("Card02OwnerA"));
	const FName OwnerB(TEXT("Card02OwnerB"));
	const FName DomainA(TEXT("Card02DomainA"));
	const FName DomainB(TEXT("Card02DomainB"));

	ON_SCOPE_EXIT
	{
		Registry.UnregisterOwner(OwnerA);
		Registry.UnregisterOwner(OwnerB);
	};

	FFluxPrimeDomainDescriptor DescA;
	DescA.Domain = DomainA;
	DescA.OwnerModule = OwnerA;
	Registry.RegisterDomain(DescA);

	FFluxPrimeDomainDescriptor DescB;
	DescB.Domain = DomainB;
	DescB.OwnerModule = OwnerB;
	Registry.RegisterDomain(DescB);

	{
		TFluxPrimeStateRegistrar<FFluxPrimeBaseState> RegStateA(DomainA, nullptr, OwnerA);
		TFluxPrimeTransitionRegistrar<FFluxPrimeRegistryTestTransitionB> RegTransA(DomainA, nullptr, OwnerA);
		TFluxPrimeTransitionWrapperRegistrar<FFluxPrimeBaseStateTransition> RegWrapA(DomainA, nullptr, OwnerA, true);

		TFluxPrimeStateRegistrar<FFluxPrimeBaseState> RegStateB(DomainB, nullptr, OwnerB);
	}

	TestTrue(TEXT("OwnerA state registered"),
		Registry.IsStateRegistered(DomainA, FFluxPrimeBaseState::StaticStruct()));
	TestTrue(TEXT("OwnerA transition registered"),
		Registry.GetRegisteredTransitionStructs(DomainA).Contains(FFluxPrimeRegistryTestTransitionB::StaticStruct()));
	TestEqual(TEXT("OwnerA default wrapper registered"),
		Registry.GetDefaultTransitionWrapper(DomainA), FFluxPrimeBaseStateTransition::StaticStruct());
	TestNotNull(TEXT("OwnerA domain registered"), Registry.FindDomain(DomainA));

	// UnregisterOwner(NAME_None) must be a no-op.
	const uint64 RevisionBeforeNone = Registry.GetRevision();
	Registry.UnregisterOwner(NAME_None);
	TestEqual(TEXT("UnregisterOwner(NAME_None) does not advance revision"),
		Registry.GetRevision(), RevisionBeforeNone);
	TestTrue(TEXT("OwnerA survives UnregisterOwner(NAME_None)"),
		Registry.IsStateRegistered(DomainA, FFluxPrimeBaseState::StaticStruct()));

	// Unregistering OwnerA removes all OwnerA artifacts while preserving OwnerB and fluxPrime entries.
	Registry.UnregisterOwner(OwnerA);
	TestFalse(TEXT("OwnerA state removed after UnregisterOwner"),
		Registry.IsStateRegistered(DomainA, FFluxPrimeBaseState::StaticStruct()));
	TestFalse(TEXT("OwnerA transition removed after UnregisterOwner"),
		Registry.GetRegisteredTransitionStructs(DomainA).Contains(FFluxPrimeRegistryTestTransitionB::StaticStruct()));
	TestNull(TEXT("OwnerA default wrapper removed after UnregisterOwner"),
		Registry.GetDefaultTransitionWrapper(DomainA));
	TestNull(TEXT("OwnerA domain removed after UnregisterOwner"), Registry.FindDomain(DomainA));

	TestTrue(TEXT("OwnerB state survives OwnerA unload"),
		Registry.IsStateRegistered(DomainB, FFluxPrimeBaseState::StaticStruct()));
	TestNotNull(TEXT("OwnerB domain survives OwnerA unload"), Registry.FindDomain(DomainB));
	TestTrue(TEXT("fluxPrime auto-owned state survives OwnerA unload"),
		Registry.IsStateRegistered(TestDomain, FFluxPrimeRegistryTestState::StaticStruct()));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRegistryNeutralDomainSupportTest,
	"FluxPrime.StateMachine.Registry.NeutralDomainAndDefaultWrapperFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeRegistryNeutralDomainSupportTest::RunTest(const FString& Parameters)
{
	FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();

	const FFluxPrimeDomainDescriptor DefaultDescriptor;
	TestTrue(TEXT("FFluxPrimeDomainDescriptor defaults bAcceptsNeutralStates to true"),
		DefaultDescriptor.bAcceptsNeutralStates);

	const FName NeutralOwner(TEXT("Card02NeutralOwner"));
	const FName AcceptOwner(TEXT("Card02AcceptOwner"));
	const FName RejectOwner(TEXT("Card02RejectOwner"));
	const FName OwnWrapperOwner(TEXT("Card02OwnWrapperOwner"));

	const FName AcceptDomain(TEXT("Card02AcceptDomain"));
	const FName RejectDomain(TEXT("Card02RejectDomain"));
	const FName OwnWrapperDomain(TEXT("Card02OwnWrapperDomain"));
	const FName UnregisteredDomain(TEXT("Card02UnregisteredDomain"));

	ON_SCOPE_EXIT
	{
		Registry.UnregisterOwner(NeutralOwner);
		Registry.UnregisterOwner(AcceptOwner);
		Registry.UnregisterOwner(RejectOwner);
		Registry.UnregisterOwner(OwnWrapperOwner);
	};

	UScriptStruct* const NeutralStateStruct = FFluxPrimeBaseState::StaticStruct();
	UScriptStruct* const NeutralTransitionStruct = FFluxPrimeRegistryTestTransitionB::StaticStruct();
	UScriptStruct* const NeutralWrapperStruct = FFluxPrimeBaseStateTransition::StaticStruct();
	UScriptStruct* const DomainOnlyStateStruct = FFluxPrimeRegistryTestState::StaticStruct();
	UScriptStruct* const DomainOwnWrapperStruct = FFluxPrimeTransitionFragment::StaticStruct();

	// Register neutral (NAME_None) state, transition, and default transition wrapper.
	{
		FFluxPrimeRegisteredStateType NeutralState;
		NeutralState.OwnerModule = NeutralOwner;
		NeutralState.DomainName = NAME_None;
		NeutralState.GetStruct = &FFluxPrimeBaseState::StaticStruct;
		Registry.RegisterState(NeutralState);

		FFluxPrimeRegisteredTransitionType NeutralTransition;
		NeutralTransition.OwnerModule = NeutralOwner;
		NeutralTransition.DomainName = NAME_None;
		NeutralTransition.GetStruct = &FFluxPrimeRegistryTestTransitionB::StaticStruct;
		Registry.RegisterTransition(NeutralTransition);

		FFluxPrimeRegisteredTransitionWrapperType NeutralWrapper;
		NeutralWrapper.OwnerModule = NeutralOwner;
		NeutralWrapper.DomainName = NAME_None;
		NeutralWrapper.GetStruct = &FFluxPrimeBaseStateTransition::StaticStruct;
		NeutralWrapper.bDefaultWrapper = true;
		Registry.RegisterTransitionWrapper(NeutralWrapper);
	}

	// Register accepting domain (default bAcceptsNeutralStates = true) with no default wrapper of its own.
	{
		FFluxPrimeDomainDescriptor Desc;
		Desc.Domain = AcceptDomain;
		Desc.OwnerModule = AcceptOwner;
		Registry.RegisterDomain(Desc);

		FFluxPrimeRegisteredStateType DomainState;
		DomainState.OwnerModule = AcceptOwner;
		DomainState.DomainName = AcceptDomain;
		DomainState.GetStruct = &FFluxPrimeRegistryTestState::StaticStruct;
		Registry.RegisterState(DomainState);
	}

	// Register opt-out domain (bAcceptsNeutralStates = false).
	{
		FFluxPrimeDomainDescriptor Desc;
		Desc.Domain = RejectDomain;
		Desc.OwnerModule = RejectOwner;
		Desc.bAcceptsNeutralStates = false;
		Registry.RegisterDomain(Desc);
	}

	// Register accepting domain WITH its own explicit default wrapper.
	{
		FFluxPrimeDomainDescriptor Desc;
		Desc.Domain = OwnWrapperDomain;
		Desc.OwnerModule = OwnWrapperOwner;
		Desc.bAcceptsNeutralStates = true;
		Registry.RegisterDomain(Desc);

		FFluxPrimeRegisteredTransitionWrapperType DomainWrapper;
		DomainWrapper.OwnerModule = OwnWrapperOwner;
		DomainWrapper.DomainName = OwnWrapperDomain;
		DomainWrapper.GetStruct = &FFluxPrimeTransitionFragment::StaticStruct;
		DomainWrapper.bDefaultWrapper = true;
		Registry.RegisterTransitionWrapper(DomainWrapper);
	}

	// 1. Direct NAME_None queries return neutral entries.
	TestTrue(TEXT("Neutral state resolves when querying NAME_None"),
		Registry.IsStateRegistered(NAME_None, NeutralStateStruct));
	TestFalse(TEXT("Null struct is never registered"),
		Registry.IsStateRegistered(NAME_None, nullptr));
	TestTrue(TEXT("NAME_None state list contains neutral state"),
		Registry.GetRegisteredStateStructs(NAME_None).Contains(NeutralStateStruct));
	TestTrue(TEXT("NAME_None transition list contains neutral transition"),
		Registry.GetRegisteredTransitionStructs(NAME_None).Contains(NeutralTransitionStruct));
	TestTrue(TEXT("NAME_None wrapper list contains neutral wrapper"),
		Registry.GetRegisteredTransitionWrapperStructs(NAME_None).Contains(NeutralWrapperStruct));
	TestEqual(TEXT("NAME_None default wrapper returns neutral default wrapper"),
		Registry.GetDefaultTransitionWrapper(NAME_None), NeutralWrapperStruct);

	// 2. Domain with bAcceptsNeutralStates == true includes neutral entries + falls back for default wrapper.
	TestTrue(TEXT("Accepting domain resolves neutral state"),
		Registry.IsStateRegistered(AcceptDomain, NeutralStateStruct));
	TestTrue(TEXT("Accepting domain resolves its own state"),
		Registry.IsStateRegistered(AcceptDomain, DomainOnlyStateStruct));
	{
		const TArray<UScriptStruct*> AcceptStates = Registry.GetRegisteredStateStructs(AcceptDomain);
		TestTrue(TEXT("Accepting domain state list contains own state"), AcceptStates.Contains(DomainOnlyStateStruct));
		TestTrue(TEXT("Accepting domain state list contains neutral state"), AcceptStates.Contains(NeutralStateStruct));
	}
	TestTrue(TEXT("Accepting domain transition list contains neutral transition"),
		Registry.GetRegisteredTransitionStructs(AcceptDomain).Contains(NeutralTransitionStruct));
	TestTrue(TEXT("Accepting domain wrapper list contains neutral wrapper"),
		Registry.GetRegisteredTransitionWrapperStructs(AcceptDomain).Contains(NeutralWrapperStruct));
	TestEqual(TEXT("Accepting domain without own default wrapper falls back to neutral default wrapper"),
		Registry.GetDefaultTransitionWrapper(AcceptDomain), NeutralWrapperStruct);

	// 3. Deduplication when the same struct is registered in both AcceptDomain and NAME_None.
	{
		FFluxPrimeRegisteredStateType DupState;
		DupState.OwnerModule = AcceptOwner;
		DupState.DomainName = AcceptDomain;
		DupState.GetStruct = &FFluxPrimeBaseState::StaticStruct;
		Registry.RegisterState(DupState);

		const TArray<UScriptStruct*> DedupStates = Registry.GetRegisteredStateStructs(AcceptDomain);
		int32 NeutralOccurrences = 0;
		for (const UScriptStruct* Struct : DedupStates)
		{
			if (Struct == NeutralStateStruct)
			{
				++NeutralOccurrences;
			}
		}
		TestEqual(TEXT("Neutral state registered in both domain and NAME_None is deduplicated"),
			NeutralOccurrences, 1);
	}

	// 4. Domain with bAcceptsNeutralStates == false opts out of all neutral entries.
	TestFalse(TEXT("Opt-out domain rejects neutral state in IsStateRegistered"),
		Registry.IsStateRegistered(RejectDomain, NeutralStateStruct));
	TestFalse(TEXT("Opt-out domain excludes neutral state from GetRegisteredStateStructs"),
		Registry.GetRegisteredStateStructs(RejectDomain).Contains(NeutralStateStruct));
	TestFalse(TEXT("Opt-out domain excludes neutral transition"),
		Registry.GetRegisteredTransitionStructs(RejectDomain).Contains(NeutralTransitionStruct));
	TestFalse(TEXT("Opt-out domain excludes neutral wrapper"),
		Registry.GetRegisteredTransitionWrapperStructs(RejectDomain).Contains(NeutralWrapperStruct));
	TestNull(TEXT("Opt-out domain does not fall back to neutral default wrapper"),
		Registry.GetDefaultTransitionWrapper(RejectDomain));

	// 5. Unregistered domain (no descriptor) does not inherit neutral entries.
	TestFalse(TEXT("Unregistered domain rejects neutral state"),
		Registry.IsStateRegistered(UnregisteredDomain, NeutralStateStruct));
	TestFalse(TEXT("Unregistered domain excludes neutral state"),
		Registry.GetRegisteredStateStructs(UnregisteredDomain).Contains(NeutralStateStruct));
	TestNull(TEXT("Unregistered domain does not inherit neutral default wrapper"),
		Registry.GetDefaultTransitionWrapper(UnregisteredDomain));

	// 6. Domain with its own default wrapper takes precedence over neutral default wrapper.
	TestEqual(TEXT("Domain default wrapper takes priority over neutral default wrapper"),
		Registry.GetDefaultTransitionWrapper(OwnWrapperDomain), DomainOwnWrapperStruct);
	{
		const TArray<UScriptStruct*> OwnWrappers = Registry.GetRegisteredTransitionWrapperStructs(OwnWrapperDomain);
		TestTrue(TEXT("Own wrapper list has domain wrapper first and neutral wrapper second"),
			OwnWrappers.Num() >= 2 && OwnWrappers[0] == DomainOwnWrapperStruct && OwnWrappers.Contains(NeutralWrapperStruct));
	}

	// 7. Init contexts expose World and GlobalStateTags while keeping legacy GetStateID intact.
	{
		const TArray<FGameplayTag> TagTable = { TagRegistryInitIdle.GetTag(), TagRegistryInitWalk.GetTag() };

		FFluxPrimeStateInitContext StateContext;
		TestNull(TEXT("StateInitContext.World defaults to nullptr"), StateContext.World);
		TestTrue(TEXT("StateInitContext.GlobalStateTags defaults empty"), StateContext.GlobalStateTags.IsEmpty());
		StateContext.GlobalStateTags = TagTable;
		TestEqual(TEXT("StateInitContext.GlobalStateTags binds array view"), StateContext.GlobalStateTags.Num(), 2);
		TestEqual(TEXT("StateInitContext.GlobalStateTags preserves index order"),
			StateContext.GlobalStateTags[1], TagRegistryInitWalk.GetTag());

		FFluxPrimeTransitionInitContext TransitionContext;
		TestTrue(TEXT("TransitionInitContext.GlobalStateTags defaults empty"),
			TransitionContext.GlobalStateTags.IsEmpty());
		TestFalse(TEXT("TransitionInitContext.GetStateID defaults unbound"),
			static_cast<bool>(TransitionContext.GetStateID));
		TransitionContext.GlobalStateTags = TagTable;
		TransitionContext.GetStateID = [&TagTable](const FGameplayTag Tag) -> int32
		{
			return TagTable.IndexOfByKey(Tag);
		};
		TestEqual(TEXT("TransitionInitContext.GlobalStateTags binds view"),
			TransitionContext.GlobalStateTags.Num(), 2);
		TestEqual(TEXT("TransitionInitContext.GetStateID remains backwards-compatible"),
			TransitionContext.GetStateID(TagRegistryInitWalk.GetTag()), 1);
	}

	return true;
}

#endif
