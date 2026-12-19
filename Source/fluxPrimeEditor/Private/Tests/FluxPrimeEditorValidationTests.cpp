#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Validation/FluxPrimeValidationService.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Tests/FluxPrimeEditorTestUtils.h"
#include "Tests/FluxPrimeSessionTestIdentity.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"

namespace
{
	FGameplayTag GetGenericValidationStateTag()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"));
	}
}

#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include <limits>

namespace FluxPrimeVATValidation
{
	// The disposable editor identity has no notify handlers. Supply neutral facts directly.
	void ValidateVariants(const UFluxPrimeAnimationData& Asset, int32 DefinitionIndex,
		const FFluxPrimeGlobalRegistry& Registry, const FFluxPrimeSystemFacts& Handlers,
		FFluxPrimeValidationReport& Report);
}

namespace
{
	bool HasVATFinding(const FFluxPrimeValidationReport& Report, FName Code, const UObject* Owner,
		const FString& Field, EFluxPrimeDiagnosticSeverity Severity = EFluxPrimeDiagnosticSeverity::Error)
	{
		return Report.Diagnostics.ContainsByPredicate([&](const FFluxPrimeDiagnostic& Finding)
		{
			return Finding.Code == Code && Finding.Asset.Get() == Owner && Finding.Field == Field && Finding.Severity == Severity;
		});
	}

	UFluxPrimeAnimationData* MakeValidationVAT(UPackage* Package)
	{
		auto* Asset = NewObject<UFluxPrimeAnimationData>(Package);
		Asset->SampleRate = 30.f;
		Asset->NumFrames = MAX_uint16;
		Asset->Animations.AddDefaulted_GetRef().EndFrame = MAX_uint16 - 1;
		auto& State = Asset->DataAnimations.AddDefaulted_GetRef();
		State.StateTag = GetGenericValidationStateTag();
		State.Variants.SetNum(2);
		for (auto& Variant : State.Variants) Variant.AnimationEndFrame = MAX_uint16 - 1;
		return Asset;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeVATProfileTest,
	"FluxPrime.Editor.Validation.VATProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeVATProfileTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FluxPrimeEditorTest::ConfigureValidManager(Fixture);
	auto* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
	auto* Identity = NewObject<UFluxPrimeEditorTestIdentity>(Fixture.Package);
	auto* States = NewObject<UFluxPrimeStateConfiguration>(Fixture.Package);
	States->StateData.AddDefaulted_GetRef().IdentityState = GetGenericValidationStateTag();
	States->StateData.AddDefaulted_GetRef().IdentityState = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"));
	Identity->Identity = TEXT("ValidationVAT");
	Identity->StateIdentity = States;
	// The profile resolves a soft path, which requires a long package name even for an in-memory VAT.
	auto* VATPackage = NewObject<UPackage>(nullptr, *FString::Printf(
		TEXT("/Game/FluxPrimeAutomation/VATProfile_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)), RF_Transient);
	auto* Asset = MakeValidationVAT(VATPackage);
	Identity->AnimationData = Asset;
	TestTrue(TEXT("The profile's VAT path resolves to the fixture asset"),
		Identity->AnimationData.ToSoftObjectPath().TryLoad() == Asset);
	auto& Entry = Catalog->ArchetypeEntityCatalog.AddDefaulted_GetRef();
	Entry.EntityIdentity = Identity;
	Entry.TotalEntityOnPool = 1;
	auto& Fragment = Fixture.Systems->SystemFragments.Add_GetRef(FInstancedStruct::Make<FFluxPrimeAnimationSystem>());
	Fragment.GetMutablePtr<FFluxPrimeAnimationSystem>()->AvailableOnLocalClient = true;
	const auto Context = FFluxPrimeConfigurationResolver::ResolveObjects(Fixture.Manager, Catalog);
	auto Validate = [&]() { return FFluxPrimeValidationService::Validate(Context); };
	auto Report = Validate();
	const FString RowsPath = TEXT("SystemFragments[0].DataTagConfig.PlaybackRows");
	TestTrue(TEXT("Variant playback requires rows"), HasVATFinding(Report, TEXT("VAT.PlaybackRows"), Fixture.Systems, RowsPath));
	TestTrue(TEXT("Unmapped states stay warnings"), HasVATFinding(Report, TEXT("VAT.MissingStateMapping"), Asset,
		TEXT("DataAnimations"), EFluxPrimeDiagnosticSeverity::Warning));

	Asset->DataAnimations[0].Variants.SetNum(1);
	TestFalse(TEXT("Legacy single clips can omit playback bindings"),
		HasVATFinding(Validate(), TEXT("VAT.PlaybackRows"), Fixture.Systems, RowsPath));
	Asset->DataAnimations[0].Variants.AddDefaulted_GetRef().AnimationEndFrame = MAX_uint16 - 1;

	const auto* Config = FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("DataTagConfig"));
	if (!TestNotNull(TEXT("Animation config"), Config)) return false;
	auto& Rows = Config->ContainerPtrToValuePtr<FAnimationSystemDataTagConfig>(Fragment.GetMutableMemory())
		->PlaybackRows.AddDefaulted_GetRef();
	auto Bind = [&](FFluxPrimeDataConfig& Column, FGameplayTag Tag)
	{
		Column.EntityDataTag = Tag;
		auto& Schema = Fixture.DataStore->DataConfigEditors.AddDefaulted_GetRef();
		Schema.DataTag = Tag;
		Schema.StructType = Column.ExpectedStructType;
		Schema.AvailableOnLocalClient = true;
	};
	Bind(Rows.ActiveClipIndex, GetGenericValidationStateTag());
	Bind(Rows.RestartSerial, FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle")));
	Bind(Rows.Cycle, FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead")));
	Bind(Rows.PendingSample, GetGenericValidationStateTag().RequestDirectParent());
	Report = Validate();
	TestFalse(TEXT("Repeated clip references share the 65535-frame atlas"), Report.Diagnostics.ContainsByPredicate(
		[](const FFluxPrimeDiagnostic& Finding) { return Finding.IsError() && Finding.Code.ToString().StartsWith(TEXT("VAT.")); }));

	Fixture.DataStore->DataConfigEditors[0].AvailableOnLocalClient = false;
	Fragment.GetMutablePtr<FFluxPrimeAnimationSystem>()->AvailableOnLocalClient = false;
	const auto Client = FFluxPrimeValidationService::ValidateRole(Context, EFluxPrimeValidationRole::Client);
	TestTrue(TEXT("Server-only animation still requires client storage"), HasVATFinding(Client,
		TEXT("Datastore.ClientBufferMissing"), Fixture.Systems, RowsPath + TEXT("[0].ActiveClipIndex")));
	Fragment.GetMutablePtr<FFluxPrimeAnimationSystem>()->AvailableOnLocalClient = true;
	Asset->SampleRate = 24.f;
	Report = Validate();
	TestTrue(TEXT("Missing client column identifies the animation binding"), HasVATFinding(Report,
		TEXT("Datastore.ClientBufferMissing"), Fixture.Systems, RowsPath + TEXT("[0].ActiveClipIndex")));
	TestTrue(TEXT("Source rate mismatch belongs to the systems asset"), HasVATFinding(Report,
		TEXT("VAT.SourceFrameRate"), Fixture.Systems, TEXT("SystemFragments[0].SourceFrameRate")));

	auto& AddedState = Asset->DataAnimations.AddDefaulted_GetRef();
	AddedState.AnimationIndex = 0;
	AddedState.AnimationEndFrame = MAX_uint16 - 1;
	const FString StatePath = TEXT("DataAnimations[1].StateTag");
	TestTrue(TEXT("Empty tag belongs to the second definition"),
		HasVATFinding(Validate(), TEXT("VAT.StateTagEmpty"), Asset, StatePath));
	AddedState.StateTag = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead"));
	TestTrue(TEXT("Valid tag outside this profile is unregistered"),
		HasVATFinding(Validate(), TEXT("VAT.StateTagUnregistered"), Asset, StatePath));
	AddedState.StateTag = GetGenericValidationStateTag();
	Asset->NumFrames = MAX_uint16 + 1;
	Asset->SampleRate = 0.f;
	Asset->Animations.AddDefaulted_GetRef().EndFrame = Asset->NumFrames;
	auto& Variants = Asset->DataAnimations[0].Variants;
	Variants[0].AnimationEndFrame--;
	Variants[1].AnimationIndex = -1;
	Variants[1].Weight = 0.f;
	Report = Validate();
	TestTrue(TEXT("One frame too many"), HasVATFinding(Report, TEXT("VAT.NumFrames"), Asset, TEXT("NumFrames")));
	TestTrue(TEXT("Zero sample rate"), HasVATFinding(Report, TEXT("VAT.SampleRate"), Asset, TEXT("SampleRate")));
	TestTrue(TEXT("Unused baked ranges checked"), HasVATFinding(Report, TEXT("VAT.BakedRange"), Asset, TEXT("Animations[1]")));
	TestTrue(TEXT("Duplicate state"), HasVATFinding(Report, TEXT("VAT.StateTagDuplicate"), Asset, TEXT("DataAnimations[1].StateTag")));
	TestTrue(TEXT("Empty variant list"), HasVATFinding(Report, TEXT("VAT.VariantsEmpty"), Asset, TEXT("DataAnimations[1].Variants")));
	TestTrue(TEXT("Stale subset of bake"), HasVATFinding(Report, TEXT("VAT.FrameOutsideClip"), Asset,
		TEXT("DataAnimations[0].Variants[0].AnimationEndFrame")));
	TestTrue(TEXT("Negative clip index"), HasVATFinding(Report, TEXT("VAT.AnimationIndexNegative"), Asset,
		TEXT("DataAnimations[0].Variants[1].AnimationIndex")));
	TestTrue(TEXT("Zero weight"), HasVATFinding(Report, TEXT("VAT.Weight"), Asset, TEXT("DataAnimations[0].Variants[1].Weight")));
	TestEqual(TEXT("Malformed clip unchanged"), Variants[1].AnimationIndex, -1);
	TestTrue(TEXT("Empty list remains empty"), Asset->DataAnimations[1].Variants.IsEmpty());
	TestFalse(TEXT("Validation leaves the package clean"), Fixture.Package->IsDirty());
	TestFalse(TEXT("Validation leaves the linked VAT package clean"), VATPackage->IsDirty());
	VATPackage->MarkAsGarbage();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeVATEventsTest,
	"FluxPrime.Editor.Validation.VATEvents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeVATEventsTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	auto* Asset = MakeValidationVAT(Fixture.Package);
	auto& State = Asset->DataAnimations[0];
	State.AnimationForceNotify = true;
	const FGameplayTag A = GetGenericValidationStateTag();
	const FGameplayTag B = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead"));
	FFluxPrimeGlobalRegistry Registry;
	Registry.NotifyIds.Add(A, 0);
	Registry.NotifyIds.Add(B, 1);
	FFluxPrimeSystemFacts Handlers;
	Handlers.bServer = Handlers.bClient = true;
	for (const FGameplayTag Tag : {A, B})
	{
		auto& Fact = Handlers.GameplayNotifyTags.AddDefaulted_GetRef();
		Fact.Tag = Tag;
		Fact.Role = EFluxPrimeConfigRole::Server;
	}
	auto Validate = [&]()
	{
		FFluxPrimeValidationReport Report;
		FluxPrimeVATValidation::ValidateVariants(*Asset, 0, Registry, Handlers, Report);
		return Report;
	};
	auto AddEvent = [&](int32 Clip, FGameplayTag Tag, int32 Frame)
	{
		auto& Event = State.Variants[Clip].Notifies.AddDefaulted_GetRef();
		Event.AnimationNotifyTag = Tag;
		Event.AnimationNotifyFrame = Frame;
	};
	AddEvent(0, A, 1);
	AddEvent(0, B, 3);
	AddEvent(1, B, 4);
	AddEvent(1, A, 1);
	const auto Authored = State;
	TestFalse(TEXT("Cross-clip frame reuse and matching playback order pass"), Validate().HasErrors());
	TestTrue(TEXT("Validation preserves the authored event order before save"),
		FFluxPrimeAnimationDefinition::StaticStruct()->CompareScriptStruct(&Authored, &State, 0));
	const FString First = TEXT("DataAnimations[0].Variants[0].Notifies");
	const FString Second = TEXT("DataAnimations[0].Variants[1].Notifies");
	AddEvent(1, A, 6);
	TestTrue(TEXT("A repeated gameplay tag requires the same count on the first clip"),
		HasVATFinding(Validate(), TEXT("VAT.GameplayCoverage"), Asset, First));
	AddEvent(0, A, 7);
	TestFalse(TEXT("Matching repeated events can use different absolute frames"), Validate().HasErrors());
	State.Variants[0].Notifies.Pop();
	State.Variants[1].Notifies.Pop();
	Registry.NotifyIds.Remove(B);
	TestTrue(TEXT("Unregistered event retains its authored index despite playback sorting"),
		HasVATFinding(Validate(), TEXT("VAT.NotifyTagUnregistered"), Asset, Second + TEXT("[0].AnimationNotifyTag")));
	Registry.NotifyIds.Add(B, 1);
	State.Variants[1].Weight = std::numeric_limits<float>::quiet_NaN();
	TestTrue(TEXT("Non-finite weight rejected"), HasVATFinding(Validate(), TEXT("VAT.Weight"), Asset,
		TEXT("DataAnimations[0].Variants[1].Weight")));
	State.Variants[1].Weight = 1.f;
	State.Variants[1].Notifies[1].AnimationNotifyFrame = MAX_uint16;
	TestTrue(TEXT("Absolute notify frame must be inside the clip"), HasVATFinding(Validate(),
		TEXT("VAT.NotifyOutsideClip"), Asset, Second + TEXT("[1].AnimationNotifyFrame")));
	State.Variants[1].Notifies[1].AnimationNotifyFrame = 4;
	TestTrue(TEXT("Collision inside a clip fails"), HasVATFinding(Validate(), TEXT("VAT.NotifyOverlap"),
		Asset, Second + TEXT("[1].AnimationNotifyFrame")));
	State.Variants[1].Notifies[1].AnimationNotifyFrame = 5;
	TestTrue(TEXT("Reordered events fail"), HasVATFinding(Validate(), TEXT("VAT.GameplayCoverage"), Asset, Second));
	State.Variants[1].Notifies[1].AnimationNotifyFrame = 1;
	State.Variants[0].Notifies.Pop();
	TestTrue(TEXT("A requirement found only in variant two fails variant one"),
		HasVATFinding(Validate(), TEXT("VAT.GameplayCoverage"), Asset, First));
	State.Variants[1].Notifies.Pop();
	const auto Disjoint = Validate();
	TestTrue(TEXT("Each variant is missing a different event"),
		HasVATFinding(Disjoint, TEXT("VAT.GameplayCoverage"), Asset, First) &&
		HasVATFinding(Disjoint, TEXT("VAT.GameplayCoverage"), Asset, Second));
	AddEvent(1, A, 1);
	AddEvent(0, B, 3);
	State.bRerollOnLoop = true;
	State.AnimationForceNotify = false;
	State.Variants[0].Notifies[0].AnimationNotifyFrame = 0;
	auto Report = Validate();
	TestTrue(TEXT("Gameplay cannot reroll"), HasVATFinding(Report, TEXT("VAT.RerollPolicy"), Asset,
		TEXT("DataAnimations[0].bRerollOnLoop")));
	TestTrue(TEXT("Essential events bypass filtering"), HasVATFinding(Report, TEXT("VAT.GameplayForce"), Asset,
		TEXT("DataAnimations[0].AnimationForceNotify")));
	TestTrue(TEXT("First sample warns"), HasVATFinding(Report, TEXT("VAT.FirstSample"), Asset,
		First + TEXT("[0].AnimationNotifyFrame"), EFluxPrimeDiagnosticSeverity::Warning));

	State.bRerollOnLoop = false;
	State.AnimationForceNotify = true;
	const auto Clip = State.Variants[1];
	State.Variants.Init(Clip, 256);
	TestFalse(TEXT("All byte ordinals usable"), Validate().HasErrors());
	State.Variants.Add(Clip);
	TestTrue(TEXT("Replicated ordinal overflow"), HasVATFinding(Validate(), TEXT("VAT.VariantOrdinal"),
		Asset, TEXT("DataAnimations[0].Variants")));
	State.Variants.SetNum(2);
	Handlers.GameplayNotifyTags[1].Role = EFluxPrimeConfigRole::Client;
	TestTrue(TEXT("Client-only gameplay handler rejected"), HasVATFinding(Validate(), TEXT("VAT.NotifyRole"),
		Asset, First + TEXT("[0].AnimationNotifyTag")));
	Handlers.GameplayNotifyTags[1].Role = EFluxPrimeConfigRole::Server;
	State.bRerollOnLoop = true;
	Handlers.CosmeticNotifyTags = Handlers.GameplayNotifyTags;
	Handlers.GameplayNotifyTags.Reset();
	TestTrue(TEXT("Missing client handlers fail"), HasVATFinding(Validate(), TEXT("VAT.NotifyRole"),
		Asset, First + TEXT("[0].AnimationNotifyTag")));
	for (auto& Fact : Handlers.CosmeticNotifyTags) Fact.Role = EFluxPrimeConfigRole::Any;
	for (int32 Frame = 5; Frame < 19; ++Frame) AddEvent(0, A, Frame);
	TestTrue(TEXT("Cosmetic reroll and 16 events in one clip pass"), Validate().Diagnostics.IsEmpty());
	AddEvent(0, B, 19);
	Report = Validate();
	TestTrue(TEXT("Density warning only for the crowded clip"), HasVATFinding(Report, TEXT("VAT.NotifyDense"),
		Asset, First, EFluxPrimeDiagnosticSeverity::Warning));
	TestEqual(TEXT("One density warning"), Report.CountWarnings(), 1);
	Handlers.GameplayNotifyTags.Add(Handlers.CosmeticNotifyTags[0]);
	TestTrue(TEXT("Conflicting facts block reroll"), HasVATFinding(Validate(), TEXT("VAT.RerollPolicy"), Asset,
		TEXT("DataAnimations[0].bRerollOnLoop")));
	TestFalse(TEXT("Event checks leave the package clean"), Fixture.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeGenericGlobalRegistryTest,
	"FluxPrime.Editor.Validation.GenericGlobalRegistry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGenericGlobalRegistryTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	auto* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
	auto* Identity = NewObject<UFluxPrimeSessionTestIdentity>(Fixture.Package);
	auto* State = NewObject<UFluxPrimeStateConfiguration>(Fixture.Package);
	State->StateData.AddDefaulted_GetRef().IdentityState = GetGenericValidationStateTag();
	Identity->StateIdentity = State;
	Catalog->ArchetypeEntityCatalog.AddDefaulted_GetRef().EntityIdentity = Identity;

	FFluxPrimeGlobalRegistry Registry;
	Registry.Build(Catalog);
	TestTrue(TEXT("Generic identity contributes its state capability"), Registry.HasState(GetGenericValidationStateTag()));
	TestEqual(TEXT("One state is registered"), Registry.StateTags.Num(), 1);
	TestFalse(TEXT("Registry construction leaves the package clean"), Fixture.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEntityDiagnosticContractTest,
	"FluxPrime.Editor.Validation.EntityDiagnosticContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeEntityDiagnosticContractTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	auto* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
	auto* Identity = NewObject<UFluxPrimeSessionTestIdentity>(Fixture.Package);
	Identity->Identity = TEXT("GenericDiagnostic");
	Identity->bEmitValidationDiagnostic = true;
	auto& Entry = Catalog->ArchetypeEntityCatalog.AddDefaulted_GetRef();
	Entry.EntityIdentity = Identity;
	Entry.TotalEntityOnPool = 1;
	FFluxPrimeResolvedProfile Context;
	Context.EntityCatalog = Catalog;
	const auto Report = FFluxPrimeValidationService::Validate(Context);
	int32 Count = 0;
	for (const auto& Diagnostic : Report.Diagnostics)
	{
		if (Diagnostic.Code != TEXT("Test.Entity.Invariant")) continue;
		++Count;
		TestTrue(TEXT("Severity preserved"), Diagnostic.Severity == EFluxPrimeDiagnosticSeverity::Warning);
		TestTrue(TEXT("Role preserved"), Diagnostic.Role == EFluxPrimeValidationRole::Client);
		TestTrue(TEXT("Owner preserved"), Diagnostic.Asset.Get() == Identity);
		TestEqual(TEXT("Field preserved"), Diagnostic.Field, FString(TEXT("TestValue.Nested")));
		TestEqual(TEXT("Correction preserved"), Diagnostic.Correction, FString(TEXT("Fixture correction.")));
	}
	TestEqual(TEXT("Entity hook diagnostic appears exactly once"), Count, 1);
	TestFalse(TEXT("Validation leaves package clean"), Fixture.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeGenericStateDiagnosticTest,
	"FluxPrime.Editor.Validation.GenericStateDiagnostics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGenericStateDiagnosticTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	auto* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
	auto* Identity = NewObject<UFluxPrimeSessionTestIdentity>(Fixture.Package);
	auto* State = NewObject<UFluxPrimeStateConfiguration>(Fixture.Package);
	State->StateData.AddDefaulted_GetRef().IdentityState = GetGenericValidationStateTag();
	Identity->Identity = TEXT("GenericState");
	Identity->StateIdentity = State;
	auto& Entry = Catalog->ArchetypeEntityCatalog.AddDefaulted_GetRef();
	Entry.EntityIdentity = Identity;
	Entry.TotalEntityOnPool = 1;
	FFluxPrimeResolvedProfile Context;
	Context.EntityCatalog = Catalog;
	const auto Report = FFluxPrimeValidationService::Validate(Context);
	int32 Count = 0;
	for (const auto& Diagnostic : Report.Diagnostics)
	{
		if (Diagnostic.Code != TEXT("State.EmptyStateFragment")) continue;
		++Count;
		TestTrue(TEXT("Empty fragment is an error"), Diagnostic.Severity == EFluxPrimeDiagnosticSeverity::Error);
		TestTrue(TEXT("State finding is role independent"), Diagnostic.Role == EFluxPrimeValidationRole::Any);
		TestTrue(TEXT("State asset owns the finding"), Diagnostic.Asset.Get() == State);
		TestEqual(TEXT("State field path preserved"), Diagnostic.Field,
			FString(TEXT("ArchetypeEntityCatalog[0].StateData.State")));
	}
	TestEqual(TEXT("Generic state fragment is validated once"), Count, 1);
	TestFalse(TEXT("State validation leaves package clean"), Fixture.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCandidateContextTest,
	"FluxPrime.Editor.Validation.CandidatePreservesContextErrors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCandidateContextTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
	const FFluxPrimeResolvedProfile Context = FFluxPrimeConfigurationResolver::ResolveObjects(nullptr, Catalog);
	const FFluxPrimeValidationReport Report = FFluxPrimeValidationService::ValidateCandidateCatalog(Context, Catalog);
	TestTrue(TEXT("Registration retains the missing-manager error"), Report.Diagnostics.ContainsByPredicate(
		[](const FFluxPrimeDiagnostic& Diagnostic) { return Diagnostic.Code == TEXT("Context.Manager.Missing"); }));
	TestFalse(TEXT("Candidate validation leaves packages clean"), Fixture.Package->IsDirty());
	return true;
}

#endif
