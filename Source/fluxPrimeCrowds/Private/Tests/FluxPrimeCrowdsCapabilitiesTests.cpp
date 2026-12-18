// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/FluxPrimeCrowdsIdentity.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Modules/FluxPrimeCrowdsDataModule.h"
#include "Modules/FluxPrimeCrowdsSpawnerModule.h"
#include "Modules/FluxPrimeCrowdsSystemsModule.h"
#include "Systems/State/FluxPrimeCrowdsStateTransition.h"

#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "NativeGameplayTags.h"
#include "Systems/FluxPrimeCrowdsAnimationNotifySystem.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CrowdsFactsAbility, "FluxPrime.Tests.CrowdsFacts.Ability");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CrowdsFactsDead, "FluxPrime.Tests.CrowdsFacts.Dead");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CrowdsFactsSFX, "FluxPrime.Tests.CrowdsFacts.SFX");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CrowdsFactsVFX, "FluxPrime.Tests.CrowdsFacts.VFX");

namespace
{
	struct FCrowdsNotifyFactsFixture : FFluxPrimeCrowdsAnimationNotifySystem
	{
		template<typename T>
		T& AddHandler(FGameplayTag Tag)
		{
			// Set the protected property on a test value, then store the actual handler type.
			struct FTaggedHandler : T
			{
				explicit FTaggedHandler(FGameplayTag InTag) { this->NotifyTag = InTag; }
			};
			return NotifyFragments.AddDefaulted_GetRef().InitializeAs<T>(FTaggedHandler(Tag));
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsVariantDiscoveryTest,
	"FluxPrime.Framework.Capabilities.CrowdsVariantDiscovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeCrowdsVariantDiscoveryTest::RunTest(const FString& Parameters)
{
	auto* Identity = NewObject<UFluxPrimeCrowdsIdentity>();
	auto* Animation = NewObject<UFluxPrimeAnimationData>();
	Identity->AnimationData = Animation;
	Animation->DataAnimations.SetNum(3);
	auto& Definition = Animation->DataAnimations[0];
	Definition.Notifies.AddDefaulted_GetRef().AnimationNotifyTag = TAG_CrowdsFactsVFX;
	Definition.Variants.SetNum(2);
	Definition.Variants[0].Notifies.AddDefaulted_GetRef().AnimationNotifyTag = TAG_CrowdsFactsSFX;
	auto& Second = Definition.Variants[1].Notifies;
	Second.AddDefaulted_GetRef().AnimationNotifyTag = TAG_CrowdsFactsSFX;
	Second.AddDefaulted_GetRef().AnimationNotifyTag = TAG_CrowdsFactsAbility;
	auto& NextClip = Animation->DataAnimations[1].Variants.AddDefaulted_GetRef();
	NextClip.Notifies.AddDefaulted_GetRef().AnimationNotifyTag = TAG_CrowdsFactsDead;
	// An empty current definition must not revive the legacy list either.
	Animation->DataAnimations[2].Notifies.AddDefaulted_GetRef().AnimationNotifyTag = TAG_CrowdsFactsVFX;

	FFluxPrimeGlobalTagSnapshot Tags;
	Identity->GetGlobalTags(Tags);
	const TArray<FGameplayTag> Expected = { TAG_CrowdsFactsSFX, TAG_CrowdsFactsAbility, TAG_CrowdsFactsDead };
	TestTrue(TEXT("Only effective variants contribute, in first-seen order"), Tags.NotifyTags == Expected);
	TestTrue(TEXT("The repeated tag is recorded without another ID"),
		Tags.DuplicateNotifyTags.Num() == 1 && Tags.DuplicateNotifyTags[0] == TAG_CrowdsFactsSFX);

	auto* NextIdentity = NewObject<UFluxPrimeCrowdsIdentity>();
	auto* NextAnimation = NewObject<UFluxPrimeAnimationData>();
	NextIdentity->AnimationData = NextAnimation;
	auto& NextDefinition = NextAnimation->DataAnimations.AddDefaulted_GetRef();
	auto& MoreNotifies = NextDefinition.Variants.AddDefaulted_GetRef().Notifies;
	MoreNotifies.AddDefaulted_GetRef().AnimationNotifyTag = TAG_CrowdsFactsDead;
	MoreNotifies.AddDefaulted_GetRef().AnimationNotifyTag = TAG_CrowdsFactsVFX;
	NextIdentity->GetGlobalTags(Tags);
	TestTrue(TEXT("The next archetype reuses earlier IDs and appends only new tags"),
		Tags.NotifyTags.Num() == 4 && Tags.NotifyTags[2] == TAG_CrowdsFactsDead && Tags.NotifyTags[3] == TAG_CrowdsFactsVFX);

	// The manager adopts this ordered array as its ID table. Resolve a real handler against it.
	FCrowdsNotifyFactsFixture System;
	auto& Handler = System.AddHandler<FFluxPrimeCrowdsNotifyAbility>(TAG_CrowdsFactsAbility);
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	FFluxPrimeCrowdsNotifyAbilityContext Context;
	Context.dataStores = &Stores;
	Context.getNotifyID = [&Tags](FGameplayTag Tag) { return Tags.NotifyTags.IndexOfByKey(Tag); };
	Handler.Initialized(Context);
	TestEqual(TEXT("Variant two alone registers the ability at ID one"), Handler.GetNotifyID(), 1);

	Second.InsertDefaulted(1);
	FFluxPrimeGlobalTagSnapshot Invalid;
	Identity->GetGlobalTags(Invalid);
	TestTrue(TEXT("An empty tag cannot shift subsequent IDs"), Invalid.NotifyTags == Expected);
	TestTrue(TEXT("The diagnostic identifies the nested notify field"), Invalid.InvalidTagFields.Num() == 1 &&
		Invalid.InvalidTagFields[0] == TEXT("Animation.DataAnimations[0].Variants[1].Notifies[1].AnimationNotifyTag"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsNotifyRoleFactsTest,
	"FluxPrime.Framework.Capabilities.CrowdsNotifyRoleFacts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeCrowdsNotifyRoleFactsTest::RunTest(const FString& Parameters)
{
	FCrowdsNotifyFactsFixture System;
	System.AvailableOnLocalServer = true;
	System.AvailableOnLocalClient = true;
	System.AddHandler<FFluxPrimeCrowdsNotifyAbility>(TAG_CrowdsFactsAbility);
	System.AddHandler<FFluxPrimeCrowdsNotifyDead>(TAG_CrowdsFactsDead);
	System.AddHandler<FFluxPrimeCrowdsNotifySpawnSFX>(TAG_CrowdsFactsSFX);
	System.AddHandler<FFluxPrimeCrowdsNotifySpawnVFX>(TAG_CrowdsFactsVFX);
	System.AddHandler<FFluxPrimeCrowdsNotifyAbility>(FGameplayTag());

	FFluxPrimeSystemFacts Facts;
	System.GetConfigurationFacts(Facts);
	TestTrue(TEXT("Ability executor requirement retained once"), Facts.RequiredCapabilities.Num() == 1 &&
		Facts.RequiredCapabilities[0].Capability == TEXT("AbilityExecutor"));
	if (TestEqual(TEXT("Two gameplay handlers"), Facts.GameplayNotifyTags.Num(), 2))
	{
		const auto& Ability = Facts.GameplayNotifyTags[0];
		const auto& Dead = Facts.GameplayNotifyTags[1];
		TestTrue(TEXT("Ability is authoritative"), Ability.Tag == TAG_CrowdsFactsAbility &&
			Ability.Role == EFluxPrimeConfigRole::Server);
		TestTrue(TEXT("Dead is authoritative"), Dead.Tag == TAG_CrowdsFactsDead &&
			Dead.Role == EFluxPrimeConfigRole::Server);
		TestEqual(TEXT("Handler provenance"), Dead.Field, FString(TEXT("NotifyFragments[1].NotifyTag")));
	}
	TestEqual(TEXT("Two cosmetic handlers on each enabled role"), Facts.CosmeticNotifyTags.Num(), 4);
	System.AvailableOnLocalServer = false;
	FFluxPrimeSystemFacts Client;
	System.GetConfigurationFacts(Client);
	TestTrue(TEXT("Client alone cannot supply gameplay handlers"), Client.GameplayNotifyTags.IsEmpty());
	if (TestEqual(TEXT("Client retains only cosmetic handlers"), Client.CosmeticNotifyTags.Num(), 2))
	{
		TestTrue(TEXT("Sound on client"), Client.CosmeticNotifyTags[0].Tag == TAG_CrowdsFactsSFX &&
			Client.CosmeticNotifyTags[0].Role == EFluxPrimeConfigRole::Client);
		TestTrue(TEXT("Visuals on client"), Client.CosmeticNotifyTags[1].Tag == TAG_CrowdsFactsVFX &&
			Client.CosmeticNotifyTags[1].Role == EFluxPrimeConfigRole::Client);
	}

	FCrowdsNotifyFactsFixture Unknown;
	Unknown.AddHandler<FFluxPrimeNotifyBase>(TAG_CrowdsFactsDead);
	FFluxPrimeSystemFacts Missing;
	Unknown.GetConfigurationFacts(Missing);
	TestTrue(TEXT("An unsupported handler proves neither policy"),
		Missing.GameplayNotifyTags.IsEmpty() && Missing.CosmeticNotifyTags.IsEmpty());

	Unknown.AddHandler<FFluxPrimeCrowdsNotifyDead>(TAG_CrowdsFactsAbility);
	Unknown.AddHandler<FFluxPrimeCrowdsNotifySpawnSFX>(TAG_CrowdsFactsAbility);
	FFluxPrimeSystemFacts Conflict;
	Unknown.GetConfigurationFacts(Conflict);
	TestTrue(TEXT("Conflicting classifications remain visible to policy consumers"),
		Conflict.GameplayNotifyTags.Num() == 1 && Conflict.CosmeticNotifyTags.Num() == 1 &&
		Conflict.GameplayNotifyTags[0].Tag == Conflict.CosmeticNotifyTags[0].Tag);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsDescriptorTest,
	"FluxPrime.Framework.Capabilities.CrowdsDescriptor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeCrowdsDescriptorTest::RunTest(const FString& Parameters)
{
	const FFluxPrimeDomainDescriptor* Descriptor =
		FFluxPrimeStateMachineRegistry::Get().FindDomain(FName(TEXT("Crowds")));
	if (!TestNotNull(TEXT("Crowds descriptor is registered"), Descriptor))
	{
		return false;
	}

	TestEqual(TEXT("Owner module is fluxPrimeCrowds"), Descriptor->OwnerModule, FName(TEXT("fluxPrimeCrowds")));
	TestEqual(TEXT("Catalog limit"), Descriptor->Limits.MaxCatalogEntries, 128);
	TestEqual(TEXT("Pool limit"), Descriptor->Limits.MaxPoolCapacity, 32767);
	TestEqual(TEXT("Global state limit"), Descriptor->Limits.MaxGlobalStates, FluxPrimeMaxGlobalStateCount);
	TestTrue(TEXT("Size range declared"), Descriptor->Limits.bHasSizeRange);
	TestTrue(TEXT("Health range declared"), Descriptor->Limits.bHasHealthRange);
	TestFalse(TEXT("Neutral identity not accepted"), Descriptor->bAcceptsNeutralIdentity);

	TestEqual(TEXT("Three module requirements"), Descriptor->RequiredModules.Num(), 3);
	TestEqual(TEXT("Spawner is optional"), Descriptor->RequiredModules[2].MinCount, 0);
	TestTrue(TEXT("Spawner missing is a warning"), Descriptor->RequiredModules[2].bMissingIsWarning);
	TestEqual(TEXT("One precedence edge"), Descriptor->Precedence.Num(), 1);

	TestNotNull(TEXT("Default identity class resolves"), Descriptor->GetDefaultIdentityClass
		? Descriptor->GetDefaultIdentityClass() : nullptr);
	TestTrue(TEXT("Default wrapper is the Crowds wrapper"),
		FFluxPrimeStateMachineRegistry::Get().GetDefaultTransitionWrapper(FName(TEXT("Crowds"))) ==
		FFluxPrimeCrowdsStateTransition::StaticStruct());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeModuleRoleTest,
	"FluxPrime.Framework.Capabilities.ModuleRoles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeModuleRoleTest::RunTest(const FString& Parameters)
{
	FFluxPrimeCrowdsDataModule DataModule;
	FFluxPrimeCrowdsSystemsModule SystemsModule;
	FFluxPrimeCrowdsSpawnerModule SpawnerModule;

	TestTrue(TEXT("Data role"), DataModule.GetModuleRole() == EFluxPrimeModuleRole::Data);
	TestTrue(TEXT("Systems role"), SystemsModule.GetModuleRole() == EFluxPrimeModuleRole::Systems);
	TestTrue(TEXT("Spawner role"), SpawnerModule.GetModuleRole() == EFluxPrimeModuleRole::Spawner);
	TestEqual(TEXT("Data domain"), DataModule.GetDomainName(), FName(TEXT("Crowds")));
	TestEqual(TEXT("Systems domain"), SystemsModule.GetDomainName(), FName(TEXT("Crowds")));
	TestEqual(TEXT("Spawner domain"), SpawnerModule.GetDomainName(), FName(TEXT("Crowds")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEntityReferenceTest,
	"FluxPrime.Framework.Capabilities.EntityReferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeEntityReferenceTest::RunTest(const FString& Parameters)
{
	UFluxPrimeCrowdsIdentity* Identity = NewObject<UFluxPrimeCrowdsIdentity>();
	TestTrue(TEXT("Crowds domain binding"), Identity->GetDomainName() == FName(TEXT("Crowds")));

	TArray<FFluxPrimeConfigReference> References;
	Identity->GetConfigurationReferences(References);
	TestTrue(TEXT("Base and domain slots present"), References.Num() >= 2);
	TestTrue(TEXT("First slot is Mesh"), References[0].Slot == FName(TEXT("Mesh")));
	TestTrue(TEXT("Second slot is State"), References[1].Slot == FName(TEXT("State")));
	TestTrue(TEXT("State is required for registration"), References[1].bRequiredForRegistration);
	TestTrue(TEXT("Crowds adds the Animation slot"),
		References.ContainsByPredicate([](const FFluxPrimeConfigReference& Reference)
		{
			return Reference.Slot == FName(TEXT("Animation"));
		}));

	FString Error;
	TestFalse(TEXT("Unknown slot rejected"),
		Identity->SetConfigurationReference(FName(TEXT("Missing")), nullptr, Error));
	TestFalse(TEXT("Unknown slot reports an error"), Error.IsEmpty());
	TestTrue(TEXT("Mesh slot accepts an empty asset"),
		Identity->SetConfigurationReference(FName(TEXT("Mesh")), nullptr, Error));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsHealthDiagnosticTest,
	"FluxPrime.Framework.Capabilities.CrowdsHealthDiagnosticParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeCrowdsHealthDiagnosticTest::RunTest(const FString& Parameters)
{
	auto* Identity = NewObject<UFluxPrimeCrowdsIdentity>();
	FFluxPrimeConfigurationView View;
	FFluxPrimeCatalogCandidate Candidate;
	Candidate.Identity = Identity;
	Candidate.FieldPrefix = TEXT("ArchetypeEntityCatalog[3]");
	View.Candidate = &Candidate;
	Identity->Health = 0;
	TArray<FFluxPrimeConfigDiagnostic> Diagnostics;
	Identity->ValidateConfiguration(View, EFluxPrimeValidationPass::Draft, Diagnostics);
	TestEqual(TEXT("Draft permits zero health until registration"), Diagnostics.Num(), 0);
	Diagnostics.Reset();
	Identity->ValidateConfiguration(View, EFluxPrimeValidationPass::CatalogEntry, Diagnostics);
	if (TestEqual(TEXT("Catalog rejects zero health exactly once"), Diagnostics.Num(), 1))
	{
		TestTrue(TEXT("Health diagnostic code preserved"), Diagnostics[0].Code == TEXT("Catalog.HealthRange"));
		TestTrue(TEXT("Health severity preserved"), Diagnostics[0].Severity == EFluxPrimeConfigSeverity::Error);
		TestTrue(TEXT("Health role preserved"), Diagnostics[0].Role == EFluxPrimeConfigRole::Any);
		TestTrue(TEXT("Health owner is identity"), Diagnostics[0].Asset == FSoftObjectPath(Identity));
		TestEqual(TEXT("Health field remains identity-relative"), Diagnostics[0].Field, FString(TEXT("Health")));
	}
	return true;
}

#endif
