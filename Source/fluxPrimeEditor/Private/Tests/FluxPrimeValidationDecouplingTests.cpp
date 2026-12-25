// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationNotifySystem.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "Tests/FluxPrimeEditorTestUtils.h"
#include "Tests/FluxPrimeValidationDecouplingTestTypes.h"
#include "Validation/FluxPrimeValidationService.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TagDecouplingReflected, "FluxPrime.Test.Validation.Decoupling.Reflected");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagDecouplingProgrammatic, "FluxPrime.Test.Validation.Decoupling.Programmatic");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagDecouplingDataModuleExtra, "FluxPrime.Test.Validation.Decoupling.DataModuleExtra");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagDecouplingValidSchema, "FluxPrime.Test.Validation.Decoupling.ValidSchema");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagDecouplingStateIdle, "FluxPrime.Test.Validation.Decoupling.State.Idle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagDecouplingStateWalk, "FluxPrime.Test.Validation.Decoupling.State.Walk");

namespace
{
	const FFluxPrimeDiagnostic* FindDiagnosticByCode(const FFluxPrimeValidationReport& Report, const FName Code)
	{
		return Report.Diagnostics.FindByPredicate([Code](const FFluxPrimeDiagnostic& Diagnostic)
		{
			return Diagnostic.Code == Code;
		});
	}

	int32 CountDiagnosticsByCodeAndField(const FFluxPrimeValidationReport& Report, const FName Code,
		const FString& Field)
	{
		int32 Count = 0;
		for (const FFluxPrimeDiagnostic& Diagnostic : Report.Diagnostics)
		{
			if (Diagnostic.Code == Code && Diagnostic.Field == Field)
			{
				++Count;
			}
		}
		return Count;
	}

	UFluxPrimeEntityCatalogConfiguration* BuildTestCatalog(UPackage* Package, const int32 Count,
		const FName DomainName = NAME_None)
	{
		UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Package);
		Catalog->ArchetypeEntityCatalog.Reserve(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			UFluxPrimeDecouplingDomainIdentity* Identity = NewObject<UFluxPrimeDecouplingDomainIdentity>(Package);
			Identity->DomainName = DomainName;
			Identity->Identity = *FString::Printf(TEXT("Entry_%d"), Index);

			FFluxPrimeArchetypeEntityCatalog Entry;
			Entry.EntityIdentity = Identity;
			Entry.TotalEntityOnPool = 1;
			Catalog->ArchetypeEntityCatalog.Add(Entry);
		}
		return Catalog;
	}

	UFluxPrimeModuleConfiguration* BuildDomainManager(UPackage* Package, const FName DomainName)
	{
		UFluxPrimeModuleConfiguration* Manager = NewObject<UFluxPrimeModuleConfiguration>(Package);
		FInstancedStruct DomainFragment = FInstancedStruct::Make<FFluxPrimeDecouplingDomainModule>();
		DomainFragment.GetMutable<FFluxPrimeDecouplingDomainModule>().DomainName = DomainName;
		Manager->ModuleFragments.Add(MoveTemp(DomainFragment));
		return Manager;
	}

	UFluxPrimeStateConfiguration* BuildStateConfigWithFragments(UPackage* Package,
		const UScriptStruct* StateStruct, const UScriptStruct* WrapperStruct,
		const UScriptStruct* TransitionStruct)
	{
		UFluxPrimeStateConfiguration* StateConfig = NewObject<UFluxPrimeStateConfiguration>(Package);

		FFluxPrimeStateDataEditor& IdleState = StateConfig->StateData.AddDefaulted_GetRef();
		IdleState.IdentityState = TagDecouplingStateIdle;
		IdleState.State.InitializeAs(StateStruct);
		IdleState.Transition.InitializeAs(WrapperStruct);
		if (FFluxPrimeBaseStateTransition* Wrapper = IdleState.Transition.GetMutablePtr<FFluxPrimeBaseStateTransition>())
		{
			FFluxPrimeTransitionFragment& TransitionFragment = Wrapper->AddTransitionFragment();
			TransitionFragment.FromStateTag = TagDecouplingStateIdle;
			TransitionFragment.ToStateTag = TagDecouplingStateWalk;
			TransitionFragment.TransitionFragment.InitializeAs(TransitionStruct);
		}

		FFluxPrimeStateDataEditor& WalkState = StateConfig->StateData.AddDefaulted_GetRef();
		WalkState.IdentityState = TagDecouplingStateWalk;
		WalkState.State.InitializeAs(StateStruct);

		return StateConfig;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeDynamicCatalogLimitTest,
	"FluxPrime.Editor.Validation.DynamicCatalogEntryLimit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeDynamicCatalogLimitTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();

	const FName CustomOwner(TEXT("Card03CustomLimitOwner"));
	const FName CustomDomain256(TEXT("Card03CustomDomain256"));
	ON_SCOPE_EXIT
	{
		Registry.UnregisterOwner(CustomOwner);
	};

	FFluxPrimeDomainDescriptor CustomDescriptor;
	CustomDescriptor.Domain = CustomDomain256;
	CustomDescriptor.OwnerModule = CustomOwner;
	CustomDescriptor.Limits.MaxCatalogEntries = 256;
	CustomDescriptor.bAcceptsNeutralIdentity = true;
	Registry.RegisterDomain(MoveTemp(CustomDescriptor));

	// (a) Verify Crowds descriptor still enforces 128 when fluxPrimeCrowds is loaded.
	const FName CrowdsDomain(TEXT("Crowds"));
	if (const FFluxPrimeDomainDescriptor* CrowdsDescriptor = Registry.FindDomain(CrowdsDomain))
	{
		TestEqual(TEXT("Crowds descriptor declares MaxCatalogEntries == 128"),
			CrowdsDescriptor->Limits.MaxCatalogEntries, 128);

		UFluxPrimeModuleConfiguration* CrowdsManager = BuildDomainManager(Fixture.Package, CrowdsDomain);
		UFluxPrimeEntityCatalogConfiguration* CrowdsCatalog129 = BuildTestCatalog(Fixture.Package, 129, CrowdsDomain);

		FFluxPrimeResolvedProfile CrowdsContext;
		CrowdsContext.ManagerConfiguration = CrowdsManager;
		CrowdsContext.EntityCatalog = CrowdsCatalog129;

		const FFluxPrimeValidationReport CrowdsReport = FFluxPrimeValidationService::Validate(CrowdsContext);
		const FFluxPrimeDiagnostic* TooMany = FindDiagnosticByCode(CrowdsReport, TEXT("Catalog.TooManyEntries"));
		if (TestNotNull(TEXT("Crowds descriptor rejects 129 catalog entries"), TooMany))
		{
			TestTrue(TEXT("Crowds message interpolates 128"), TooMany->Message.Contains(TEXT("128")));
			TestTrue(TEXT("Crowds correction interpolates 0..127"), TooMany->Correction.Contains(TEXT("0..127")));
		}

		FFluxPrimeGlobalRegistry GlobalRegistry;
		const FFluxPrimeArchetypeEntityCatalog& SampleEntry = CrowdsCatalog129->ArchetypeEntityCatalog[0];
		const FFluxPrimeValidationReport EntryAt127 =
			FFluxPrimeValidationService::ValidateCatalogEntry(CrowdsContext, SampleEntry, 127, GlobalRegistry);
		TestNull(TEXT("Crowds accepts ordinal 127"), FindDiagnosticByCode(EntryAt127, TEXT("Catalog.OrdinalRange")));

		const FFluxPrimeValidationReport EntryAt128 =
			FFluxPrimeValidationService::ValidateCatalogEntry(CrowdsContext, SampleEntry, 128, GlobalRegistry);
		const FFluxPrimeDiagnostic* OrdinalErr = FindDiagnosticByCode(EntryAt128, TEXT("Catalog.OrdinalRange"));
		if (TestNotNull(TEXT("Crowds rejects ordinal 128"), OrdinalErr))
		{
			TestTrue(TEXT("Crowds ordinal message interpolates 0..127"), OrdinalErr->Message.Contains(TEXT("0..127")));
			TestTrue(TEXT("Crowds ordinal correction interpolates 128"), OrdinalErr->Correction.Contains(TEXT("128")));
		}
	}

	// (b) Custom domain with MaxCatalogEntries = 256 allows > 128 entries and rejects 257.
	{
		UFluxPrimeModuleConfiguration* CustomManager = BuildDomainManager(Fixture.Package, CustomDomain256);
		UFluxPrimeEntityCatalogConfiguration* Catalog150 = BuildTestCatalog(Fixture.Package, 150);

		FFluxPrimeResolvedProfile Context150;
		Context150.ManagerConfiguration = CustomManager;
		Context150.EntityCatalog = Catalog150;

		const FFluxPrimeValidationReport Report150 = FFluxPrimeValidationService::Validate(Context150);
		TestNull(TEXT("Custom 256-limit domain passes 150 entries without Catalog.TooManyEntries"),
			FindDiagnosticByCode(Report150, TEXT("Catalog.TooManyEntries")));

		FFluxPrimeGlobalRegistry GlobalRegistry;
		const FFluxPrimeArchetypeEntityCatalog& SampleEntry = Catalog150->ArchetypeEntityCatalog[0];
		const FFluxPrimeValidationReport EntryAt149 =
			FFluxPrimeValidationService::ValidateCatalogEntry(Context150, SampleEntry, 149, GlobalRegistry);
		TestNull(TEXT("Custom 256-limit domain accepts ordinal 149"),
			FindDiagnosticByCode(EntryAt149, TEXT("Catalog.OrdinalRange")));

		UFluxPrimeEntityCatalogConfiguration* Catalog257 = BuildTestCatalog(Fixture.Package, 257);
		FFluxPrimeResolvedProfile Context257;
		Context257.ManagerConfiguration = CustomManager;
		Context257.EntityCatalog = Catalog257;

		const FFluxPrimeValidationReport Report257 = FFluxPrimeValidationService::Validate(Context257);
		const FFluxPrimeDiagnostic* TooMany257 = FindDiagnosticByCode(Report257, TEXT("Catalog.TooManyEntries"));
		if (TestNotNull(TEXT("Custom 256-limit domain rejects 257 entries"), TooMany257))
		{
			TestTrue(TEXT("Custom message interpolates 256"), TooMany257->Message.Contains(TEXT("256")));
			TestTrue(TEXT("Custom correction interpolates 0..255"), TooMany257->Correction.Contains(TEXT("0..255")));
		}

		const FFluxPrimeValidationReport EntryAt256 =
			FFluxPrimeValidationService::ValidateCatalogEntry(Context257, SampleEntry, 256, GlobalRegistry);
		const FFluxPrimeDiagnostic* Ordinal256 = FindDiagnosticByCode(EntryAt256, TEXT("Catalog.OrdinalRange"));
		if (TestNotNull(TEXT("Custom 256-limit domain rejects ordinal 256"), Ordinal256))
		{
			TestTrue(TEXT("Custom ordinal message interpolates 0..255"), Ordinal256->Message.Contains(TEXT("0..255")));
			TestTrue(TEXT("Custom ordinal correction interpolates 256"), Ordinal256->Correction.Contains(TEXT("256")));
		}
	}

	// (c) Neutral domain (NAME_None / no descriptor) defaults to 32767 and passes > 128 entries.
	{
		UFluxPrimeModuleConfiguration* NeutralManager = BuildDomainManager(Fixture.Package, NAME_None);
		UFluxPrimeEntityCatalogConfiguration* Catalog150 = BuildTestCatalog(Fixture.Package, 150);

		FFluxPrimeResolvedProfile NeutralContext;
		NeutralContext.ManagerConfiguration = NeutralManager;
		NeutralContext.EntityCatalog = Catalog150;

		const FFluxPrimeValidationReport NeutralReport = FFluxPrimeValidationService::Validate(NeutralContext);
		TestNull(TEXT("Neutral domain passes 150 entries without Catalog.TooManyEntries"),
			FindDiagnosticByCode(NeutralReport, TEXT("Catalog.TooManyEntries")));

		FFluxPrimeGlobalRegistry GlobalRegistry;
		const FFluxPrimeArchetypeEntityCatalog& SampleEntry = Catalog150->ArchetypeEntityCatalog[0];
		const FFluxPrimeValidationReport EntryAt150 =
			FFluxPrimeValidationService::ValidateCatalogEntry(NeutralContext, SampleEntry, 150, GlobalRegistry);
		TestNull(TEXT("Neutral domain accepts ordinal 150"),
			FindDiagnosticByCode(EntryAt150, TEXT("Catalog.OrdinalRange")));

		const FFluxPrimeValidationReport EntryAt32767 =
			FFluxPrimeValidationService::ValidateCatalogEntry(NeutralContext, SampleEntry, 32767, GlobalRegistry);
		const FFluxPrimeDiagnostic* Ordinal32767 = FindDiagnosticByCode(EntryAt32767, TEXT("Catalog.OrdinalRange"));
		if (TestNotNull(TEXT("Neutral domain rejects ordinal 32767"), Ordinal32767))
		{
			TestTrue(TEXT("Neutral ordinal message interpolates 0..32766"), Ordinal32767->Message.Contains(TEXT("0..32766")));
			TestTrue(TEXT("Neutral ordinal correction interpolates 32767"), Ordinal32767->Correction.Contains(TEXT("32767")));
		}
	}

	TestFalse(TEXT("Dynamic catalog limit validation leaves package clean"), Fixture.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProgrammaticDataConsumersTest,
	"FluxPrime.Editor.Validation.ProgrammaticDataConsumers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProgrammaticDataConsumersTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;

	// Seed the datastore with one valid schema tag.
	FFluxPrimeDataConfigEditor ValidEntry;
	ValidEntry.DataTag = TagDecouplingValidSchema;
	ValidEntry.StructType = TBaseStructure<FVector>::Get();
	ValidEntry.AvailableOnLocalClient = true;
	Fixture.DataStore->DataConfigEditors.Add(ValidEntry);

	// Build data module with DataStoreIdentity + extra programmatic consumer.
	FInstancedStruct DataModuleFragment = FInstancedStruct::Make<FFluxPrimeDecouplingProgrammaticDataModule>();
	FluxPrimeEditorTest::SetObjectProperty(DataModuleFragment, TEXT("DataStoreIdentity"), Fixture.DataStore);
	{
		FFluxPrimeDecouplingProgrammaticDataModule& DataMod =
			DataModuleFragment.GetMutable<FFluxPrimeDecouplingProgrammaticDataModule>();
		DataMod.bEmitExtraConsumer = true;
		DataMod.ExtraProgrammaticConfig.EntityDataTag = TagDecouplingDataModuleExtra;
		DataMod.ExtraProgrammaticConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		DataMod.bExtraClient = false;
	}
	Fixture.Manager->ModuleFragments.Add(MoveTemp(DataModuleFragment));

	// Build systems module with one programmatic system fragment.
	FInstancedStruct SystemFragment = FInstancedStruct::Make<FFluxPrimeDecouplingProgrammaticSystem>();
	{
		FFluxPrimeDecouplingProgrammaticSystem& System =
			SystemFragment.GetMutable<FFluxPrimeDecouplingProgrammaticSystem>();
		System.AvailableOnLocalServer = true;
		System.AvailableOnLocalClient = false;
		System.ReflectedConfig.EntityDataTag = TagDecouplingReflected;
		System.ReflectedConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		System.ProgrammaticConfig.EntityDataTag = TagDecouplingProgrammatic;
		System.ProgrammaticConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		System.bEmitProgrammaticConsumer = true;
		System.bEmitDuplicateReflected = true;
	}
	Fixture.Systems->SystemFragments.Add(MoveTemp(SystemFragment));

	FInstancedStruct SystemsModuleFragment = FInstancedStruct::Make<FFluxPrimeDecouplingSystemsModule>();
	SystemsModuleFragment.GetMutable<FFluxPrimeDecouplingSystemsModule>().SetSystemsConfiguration(Fixture.Systems);
	Fixture.Manager->ModuleFragments.Add(MoveTemp(SystemsModuleFragment));

	FFluxPrimeResolvedProfile Context;
	Context.ManagerConfiguration = Fixture.Manager;
	Context.SystemsConfiguration = Fixture.Systems;
	Context.DataStoreIdentity = Fixture.DataStore;

	// Server pass: programmatic system consumer, deduplicated reflected consumer, and programmatic data-module consumer.
	const FFluxPrimeValidationReport ServerReport =
		FFluxPrimeValidationService::ValidateRole(Context, EFluxPrimeValidationRole::Server);

	TestEqual(TEXT("Programmatic system consumer surfaces missing-tag error once"),
		CountDiagnosticsByCodeAndField(ServerReport, TEXT("Datastore.ConsumerTagMissing"),
			TEXT("SystemFragments[0].ProgrammaticBuffer")),
		1);
	TestEqual(TEXT("Duplicate reflected + programmatic consumer is deduplicated to 1 error"),
		CountDiagnosticsByCodeAndField(ServerReport, TEXT("Datastore.ConsumerTagMissing"),
			TEXT("SystemFragments[0].ReflectedConfig")),
		1);
	TestEqual(TEXT("Programmatic data-module consumer surfaces missing-tag error once"),
		CountDiagnosticsByCodeAndField(ServerReport, TEXT("Datastore.ConsumerTagMissing"),
			TEXT("ModuleFragments[Data].ExtraProgrammaticBuffer")),
		1);
	TestEqual(TEXT("Valid base DataStore schema entry emits no false-positive consumer error"),
		CountDiagnosticsByCodeAndField(ServerReport, TEXT("Datastore.ConsumerTagMissing"),
			TEXT("ModuleFragments[Data].DataConfigEditors[0]")),
		0);

	// Client pass: server-only programmatic consumers are skipped on client.
	const FFluxPrimeValidationReport ClientReport =
		FFluxPrimeValidationService::ValidateRole(Context, EFluxPrimeValidationRole::Client);
	TestEqual(TEXT("Server-only programmatic system consumer is skipped on client"),
		CountDiagnosticsByCodeAndField(ClientReport, TEXT("Datastore.ConsumerTagMissing"),
			TEXT("SystemFragments[0].ProgrammaticBuffer")),
		0);
	TestEqual(TEXT("Server-only programmatic data-module consumer is skipped on client"),
		CountDiagnosticsByCodeAndField(ClientReport, TEXT("Datastore.ConsumerTagMissing"),
			TEXT("ModuleFragments[Data].ExtraProgrammaticBuffer")),
		0);

	// Add programmatic tag to schema with AvailableOnLocalClient = false and enable system on client.
	FFluxPrimeDataConfigEditor ServerOnlySchemaEntry;
	ServerOnlySchemaEntry.DataTag = TagDecouplingProgrammatic;
	ServerOnlySchemaEntry.StructType = TBaseStructure<FVector>::Get();
	ServerOnlySchemaEntry.AvailableOnLocalClient = false;
	Fixture.DataStore->DataConfigEditors.Add(ServerOnlySchemaEntry);

	Fixture.Systems->SystemFragments[0].GetMutable<FFluxPrimeDecouplingProgrammaticSystem>().AvailableOnLocalClient = true;

	const FFluxPrimeValidationReport ServerAfterFix =
		FFluxPrimeValidationService::ValidateRole(Context, EFluxPrimeValidationRole::Server);
	TestEqual(TEXT("Programmatic tag clears server missing-tag error once declared in schema"),
		CountDiagnosticsByCodeAndField(ServerAfterFix, TEXT("Datastore.ConsumerTagMissing"),
			TEXT("SystemFragments[0].ProgrammaticBuffer")),
		0);

	const FFluxPrimeValidationReport ClientAfterEnable =
		FFluxPrimeValidationService::ValidateRole(Context, EFluxPrimeValidationRole::Client);
	TestEqual(TEXT("Programmatic consumer enabled on client reports Datastore.ClientBufferMissing"),
		CountDiagnosticsByCodeAndField(ClientAfterEnable, TEXT("Datastore.ClientBufferMissing"),
			TEXT("SystemFragments[0].ProgrammaticBuffer")),
		1);

	TestFalse(TEXT("Programmatic consumer validation leaves package clean"), Fixture.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNeutralStatesValidationTest,
	"FluxPrime.Editor.Validation.NeutralStatesAndTransitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNeutralStatesValidationTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();

	const FName TestOwner(TEXT("Card03NeutralStateValidationOwner"));
	const FName AcceptNeutralDomain(TEXT("Card03AcceptNeutralDomain"));
	const FName StrictDomain(TEXT("Card03StrictNoNeutralDomain"));

	ON_SCOPE_EXIT
	{
		Registry.UnregisterOwner(TestOwner);
	};

	// Register neutral (NAME_None) shared state, transition, and wrapper.
	{
		FFluxPrimeRegisteredStateType NeutralState;
		NeutralState.OwnerModule = TestOwner;
		NeutralState.DomainName = NAME_None;
		NeutralState.GetStruct = &FFluxPrimeDecouplingNeutralState::StaticStruct;
		Registry.RegisterState(NeutralState);

		FFluxPrimeRegisteredTransitionType NeutralTransition;
		NeutralTransition.OwnerModule = TestOwner;
		NeutralTransition.DomainName = NAME_None;
		NeutralTransition.GetStruct = &FFluxPrimeDecouplingNeutralTransition::StaticStruct;
		Registry.RegisterTransition(NeutralTransition);

		FFluxPrimeRegisteredTransitionWrapperType NeutralWrapper;
		NeutralWrapper.OwnerModule = TestOwner;
		NeutralWrapper.DomainName = NAME_None;
		NeutralWrapper.GetStruct = &FFluxPrimeDecouplingNeutralWrapper::StaticStruct;
		Registry.RegisterTransitionWrapper(NeutralWrapper);
	}

	// Register accepting domain (bAcceptsNeutralStates = true) and strict domain (bAcceptsNeutralStates = false).
	{
		FFluxPrimeDomainDescriptor AcceptDesc;
		AcceptDesc.Domain = AcceptNeutralDomain;
		AcceptDesc.OwnerModule = TestOwner;
		AcceptDesc.bAcceptsNeutralStates = true;
		AcceptDesc.bAcceptsNeutralIdentity = true;
		Registry.RegisterDomain(MoveTemp(AcceptDesc));

		FFluxPrimeDomainDescriptor StrictDesc;
		StrictDesc.Domain = StrictDomain;
		StrictDesc.OwnerModule = TestOwner;
		StrictDesc.bAcceptsNeutralStates = false;
		StrictDesc.bAcceptsNeutralIdentity = true;
		Registry.RegisterDomain(MoveTemp(StrictDesc));

		FFluxPrimeRegisteredStateType StrictState;
		StrictState.OwnerModule = TestOwner;
		StrictState.DomainName = StrictDomain;
		StrictState.GetStruct = &FFluxPrimeDecouplingDomainState::StaticStruct;
		Registry.RegisterState(StrictState);

		FFluxPrimeRegisteredTransitionType StrictTransition;
		StrictTransition.OwnerModule = TestOwner;
		StrictTransition.DomainName = StrictDomain;
		StrictTransition.GetStruct = &FFluxPrimeDecouplingDomainTransition::StaticStruct;
		Registry.RegisterTransition(StrictTransition);

		FFluxPrimeRegisteredTransitionWrapperType StrictWrapper;
		StrictWrapper.OwnerModule = TestOwner;
		StrictWrapper.DomainName = StrictDomain;
		StrictWrapper.GetStruct = &FFluxPrimeDecouplingDomainWrapper::StaticStruct;
		Registry.RegisterTransitionWrapper(StrictWrapper);
	}

	auto ValidateIdentityWithStates = [&Fixture](const FName IdentityDomain, const UScriptStruct* StateStruct,
		const UScriptStruct* WrapperStruct, const UScriptStruct* TransitionStruct) -> FFluxPrimeValidationReport
	{
		UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
		UFluxPrimeDecouplingDomainIdentity* Identity = NewObject<UFluxPrimeDecouplingDomainIdentity>(Fixture.Package);
		Identity->DomainName = IdentityDomain;
		Identity->Identity = TEXT("NeutralStateTestEntity");
		Identity->StateIdentity = BuildStateConfigWithFragments(
			Fixture.Package, StateStruct, WrapperStruct, TransitionStruct);

		FFluxPrimeArchetypeEntityCatalog& Entry = Catalog->ArchetypeEntityCatalog.AddDefaulted_GetRef();
		Entry.EntityIdentity = Identity;
		Entry.TotalEntityOnPool = 1;

		FFluxPrimeResolvedProfile Context;
		Context.EntityCatalog = Catalog;
		return FFluxPrimeValidationService::Validate(Context);
	};

	// (a) Neutral identity (NAME_None) accepts neutral state, wrapper, and transition.
	{
		const FFluxPrimeValidationReport Report = ValidateIdentityWithStates(NAME_None,
			FFluxPrimeDecouplingNeutralState::StaticStruct(),
			FFluxPrimeDecouplingNeutralWrapper::StaticStruct(),
			FFluxPrimeDecouplingNeutralTransition::StaticStruct());

		TestNull(TEXT("Neutral identity accepts neutral state"),
			FindDiagnosticByCode(Report, TEXT("State.UnsupportedState")));
		TestNull(TEXT("Neutral identity accepts neutral wrapper"),
			FindDiagnosticByCode(Report, TEXT("State.UnsupportedTransition")));
		TestNull(TEXT("Neutral identity accepts neutral transition fragment"),
			FindDiagnosticByCode(Report, TEXT("State.UnsupportedTransitionFragment")));
		TestNull(TEXT("Neutral state passes catalog registration check"),
			FindDiagnosticByCode(Report, TEXT("Catalog.UnregisteredStateFragment")));
		TestNull(TEXT("Neutral transition passes catalog registration check"),
			FindDiagnosticByCode(Report, TEXT("Catalog.UnregisteredTransitionFragment")));
	}

	// (b) Neutral identity rejects domain-only state, wrapper, and transition fragment.
	{
		const FFluxPrimeValidationReport UnsupportedWrapperReport = ValidateIdentityWithStates(NAME_None,
			FFluxPrimeDecouplingDomainState::StaticStruct(),
			FFluxPrimeDecouplingDomainWrapper::StaticStruct(),
			FFluxPrimeDecouplingDomainTransition::StaticStruct());

		TestNotNull(TEXT("Neutral identity rejects domain-only state"),
			FindDiagnosticByCode(UnsupportedWrapperReport, TEXT("State.UnsupportedState")));
		TestNotNull(TEXT("Neutral identity rejects domain-only wrapper"),
			FindDiagnosticByCode(UnsupportedWrapperReport, TEXT("State.UnsupportedTransition")));

		const FFluxPrimeValidationReport UnsupportedFragmentReport = ValidateIdentityWithStates(NAME_None,
			FFluxPrimeDecouplingNeutralState::StaticStruct(),
			FFluxPrimeDecouplingNeutralWrapper::StaticStruct(),
			FFluxPrimeDecouplingDomainTransition::StaticStruct());

		TestNull(TEXT("Neutral wrapper itself is accepted"),
			FindDiagnosticByCode(UnsupportedFragmentReport, TEXT("State.UnsupportedTransition")));
		TestNotNull(TEXT("Neutral identity rejects domain-only transition fragment inside neutral wrapper"),
			FindDiagnosticByCode(UnsupportedFragmentReport, TEXT("State.UnsupportedTransitionFragment")));
	}

	// (c) Domain with bAcceptsNeutralStates == true accepts neutral state, wrapper, and transition.
	{
		const FFluxPrimeValidationReport Report = ValidateIdentityWithStates(AcceptNeutralDomain,
			FFluxPrimeDecouplingNeutralState::StaticStruct(),
			FFluxPrimeDecouplingNeutralWrapper::StaticStruct(),
			FFluxPrimeDecouplingNeutralTransition::StaticStruct());

		TestNull(TEXT("Accepting domain allows neutral state"),
			FindDiagnosticByCode(Report, TEXT("State.UnsupportedState")));
		TestNull(TEXT("Accepting domain allows neutral wrapper"),
			FindDiagnosticByCode(Report, TEXT("State.UnsupportedTransition")));
		TestNull(TEXT("Accepting domain allows neutral transition fragment"),
			FindDiagnosticByCode(Report, TEXT("State.UnsupportedTransitionFragment")));
	}

	// (d) Domain with bAcceptsNeutralStates == false rejects neutral state, wrapper, and transition fragment.
	{
		const FFluxPrimeValidationReport UnsupportedWrapperReport = ValidateIdentityWithStates(StrictDomain,
			FFluxPrimeDecouplingNeutralState::StaticStruct(),
			FFluxPrimeDecouplingNeutralWrapper::StaticStruct(),
			FFluxPrimeDecouplingNeutralTransition::StaticStruct());

		TestNotNull(TEXT("Strict domain rejects neutral state"),
			FindDiagnosticByCode(UnsupportedWrapperReport, TEXT("State.UnsupportedState")));
		TestNotNull(TEXT("Strict domain rejects neutral wrapper"),
			FindDiagnosticByCode(UnsupportedWrapperReport, TEXT("State.UnsupportedTransition")));

		const FFluxPrimeValidationReport UnsupportedFragmentReport = ValidateIdentityWithStates(StrictDomain,
			FFluxPrimeDecouplingDomainState::StaticStruct(),
			FFluxPrimeDecouplingDomainWrapper::StaticStruct(),
			FFluxPrimeDecouplingNeutralTransition::StaticStruct());

		TestNull(TEXT("Strict domain accepts its own wrapper"),
			FindDiagnosticByCode(UnsupportedFragmentReport, TEXT("State.UnsupportedTransition")));
		TestNotNull(TEXT("Strict domain rejects neutral transition fragment inside domain wrapper"),
			FindDiagnosticByCode(UnsupportedFragmentReport, TEXT("State.UnsupportedTransitionFragment")));
	}

	// (e) Domain with bAcceptsNeutralStates == false still accepts its own domain structs.
	{
		const FFluxPrimeValidationReport Report = ValidateIdentityWithStates(StrictDomain,
			FFluxPrimeDecouplingDomainState::StaticStruct(),
			FFluxPrimeDecouplingDomainWrapper::StaticStruct(),
			FFluxPrimeDecouplingDomainTransition::StaticStruct());

		TestNull(TEXT("Strict domain accepts its own state"),
			FindDiagnosticByCode(Report, TEXT("State.UnsupportedState")));
		TestNull(TEXT("Strict domain accepts its own wrapper"),
			FindDiagnosticByCode(Report, TEXT("State.UnsupportedTransition")));
		TestNull(TEXT("Strict domain accepts its own transition fragment"),
			FindDiagnosticByCode(Report, TEXT("State.UnsupportedTransitionFragment")));
	}

	TestFalse(TEXT("Neutral state validation leaves package clean"), Fixture.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeValidationNeutralNotifyFactsTest,
	"FluxPrime.Editor.Validation.NeutralNotifyFactsDecoupling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeValidationNeutralNotifyFactsTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;

	UFluxPrimeAnimationData* Anim = NewObject<UFluxPrimeAnimationData>(GetTransientPackage());
	Anim->SampleRate = 30.0f;
	Anim->NumFrames = 40;
	FAnimToTextureAnimInfo& B0 = Anim->Animations.AddDefaulted_GetRef();
	B0.StartFrame = 0; B0.EndFrame = 19;
	FAnimToTextureAnimInfo& B1 = Anim->Animations.AddDefaulted_GetRef();
	B1.StartFrame = 20; B1.EndFrame = 39;

	FFluxPrimeAnimationDefinition& Def = Anim->DataAnimations.AddDefaulted_GetRef();
	Def.StateTag = TagDecouplingStateWalk;
	Def.bRerollOnLoop = true;
	Def.Variants.SetNum(2);
	Def.Variants[0].AnimationIndex = 0;
	Def.Variants[0].AnimationStartFrame = 0;
	Def.Variants[0].AnimationEndFrame = 19;
	Def.Variants[0].Notifies.Add({ TagDecouplingValidSchema, 5 });
	Def.Variants[1].AnimationIndex = 1;
	Def.Variants[1].AnimationStartFrame = 20;
	Def.Variants[1].AnimationEndFrame = 39;
	Def.Variants[1].Notifies.Add({ TagDecouplingValidSchema, 25 });

	UFluxPrimeStateConfiguration* StateCfg = NewObject<UFluxPrimeStateConfiguration>(Fixture.Package);
	StateCfg->StateData.AddDefaulted_GetRef().IdentityState = TagDecouplingStateWalk;

	UFluxPrimeEntityConfiguration* Entity = NewObject<UFluxPrimeEntityConfiguration>(Fixture.Package);
	Entity->Identity = TEXT("NeutralNotifyEntity");
	Entity->StateIdentity = StateCfg;
	Entity->AnimationData = Anim;

	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
	FFluxPrimeArchetypeEntityCatalog& Entry = Catalog->ArchetypeEntityCatalog.AddDefaulted_GetRef();
	Entry.EntityIdentity = Entity;
	Entry.TotalEntityOnPool = 2;

	// Use neutral FFluxPrimeAnimationNotifySystem with an unclassified (Unknown) notify -> fails closed without Crowds symbols.
	UFluxPrimeSystemsConfiguration* Systems = NewObject<UFluxPrimeSystemsConfiguration>(Fixture.Package);
	{
		FInstancedStruct NotifySysFrag = FInstancedStruct::Make<FFluxPrimeAnimationNotifySystem>();
		auto& NotifySys = NotifySysFrag.GetMutable<FFluxPrimeAnimationNotifySystem>();
		FInstancedStruct BaseNotify = FInstancedStruct::Make<FFluxPrimeNotifyBase>();
		if (FStructProperty* TagProp = FindFProperty<FStructProperty>(FFluxPrimeNotifyBase::StaticStruct(), TEXT("NotifyTag")))
		{
			TagProp->CopyCompleteValue(TagProp->ContainerPtrToValuePtr<void>(BaseNotify.GetMutableMemory()), &TagDecouplingValidSchema);
		}
		NotifySys.AddNotifyFragment(MoveTemp(BaseNotify));
		Systems->SystemFragments.Add(MoveTemp(NotifySysFrag));
	}

	FFluxPrimeResolvedProfile Context;
	Context.EntityCatalog = Catalog;
	Context.SystemsConfiguration = Systems;

	const FFluxPrimeValidationReport Report = FFluxPrimeValidationService::Validate(Context);
	TestNotNull(TEXT("Unclassified neutral notify fails closed with VAT.NotifyRoleUnknown"),
		FindDiagnosticByCode(Report, TEXT("VAT.NotifyRoleUnknown")));
	TestNotNull(TEXT("bRerollOnLoop with Unknown notify policy fails with VAT.RerollRequiresCosmetic"),
		FindDiagnosticByCode(Report, TEXT("VAT.RerollRequiresCosmetic")));
	TestFalse(TEXT("Neutral notify validation leaves package clean"), Fixture.Package->IsDirty());
	return true;
}

#endif
