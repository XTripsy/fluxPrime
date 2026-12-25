#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Validation/FluxPrimeValidationService.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Modules/FluxPrimeDataModule.h"
#include "Framework/Modules/FluxPrimeSpawnerModule.h"
#include "Framework/Systems/FluxPrimeSnapshotSystem.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationNotifySystem.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Tests/FluxPrimeEditorTestUtils.h"
#include "Tests/FluxPrimeSessionTestIdentity.h"
#include "Tests/FluxPrimeValidationDecouplingTestTypes.h"
#include "UObject/UnrealType.h"

namespace
{
	FGameplayTag GetGenericValidationStateTag()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"));
	}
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeMultiVariantVATAndPlaybackValidationTest,
	"FluxPrime.Editor.Validation.MultiVariantVATAndPlaybackSchema",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeMultiVariantVATAndPlaybackValidationTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;

	const FGameplayTag StateWalk = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"));
	const FGameplayTag TagCosmetic = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"));
	const FGameplayTag TagGameplay = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead"));
	const FGameplayTag TagClip = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"));
	const FGameplayTag TagCycle = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"));
	const FGameplayTag TagSerial = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead"));
	const FGameplayTag TagPending = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Attack"));
	if (!StateWalk.IsValid() || !TagCosmetic.IsValid() || !TagGameplay.IsValid() || !TagPending.IsValid())
	{
		AddError(TEXT("Expected core gameplay tags to be registered."));
		return false;
	}

	auto HasCode = [](const FFluxPrimeValidationReport& Report, const FName Code, const TCHAR* FieldSubstr = nullptr)
	{
		return Report.Diagnostics.ContainsByPredicate([Code, FieldSubstr](const FFluxPrimeDiagnostic& D)
		{
			return D.Code == Code && (!FieldSubstr || D.Field.Contains(FieldSubstr));
		});
	};

	auto BuildBaseProfile = [&](UFluxPrimeAnimationData*& OutAnim, UFluxPrimeSystemsConfiguration*& OutSystems,
		UFluxPrimeDataStoreConfiguration*& OutDataStore, UFluxPrimeModuleConfiguration*& OutManager)
	{
		OutDataStore = NewObject<UFluxPrimeDataStoreConfiguration>(Fixture.Package);
		OutDataStore->DataConfigEditors.Add({ TagClip, FFluxPrimeWrapperInt32::StaticStruct(), true });
		OutDataStore->DataConfigEditors.Add({ TagCycle, FFluxPrimeWrapperUint32::StaticStruct(), true });
		OutDataStore->DataConfigEditors.Add({ TagSerial, FFluxPrimeWrapperUint32::StaticStruct(), true });
		OutDataStore->DataConfigEditors.Add({ TagPending, FFluxPrimePendingAnimationSample::StaticStruct(), true });

		OutAnim = NewObject<UFluxPrimeAnimationData>(GetTransientPackage());
		OutAnim->SampleRate = 30.0f;
		OutAnim->NumFrames = 65535;
		FAnimToTextureAnimInfo& Bake0 = OutAnim->Animations.AddDefaulted_GetRef();
		Bake0.StartFrame = 0; Bake0.EndFrame = 29;
		FAnimToTextureAnimInfo& Bake1 = OutAnim->Animations.AddDefaulted_GetRef();
		Bake1.StartFrame = 0; Bake1.EndFrame = 29;

		FFluxPrimeAnimationDefinition& Def = OutAnim->DataAnimations.AddDefaulted_GetRef();
		Def.StateTag = StateWalk;
		Def.AnimationForceNotify = true;
		Def.Variants.SetNum(2);
		Def.Variants[0].AnimationIndex = 0;
		Def.Variants[0].AnimationStartFrame = 0;
		Def.Variants[0].AnimationEndFrame = 29;
		Def.Variants[0].Notifies.Add({ TagCosmetic, 10 });
		Def.Variants[1].AnimationIndex = 1;
		Def.Variants[1].AnimationStartFrame = 0;
		Def.Variants[1].AnimationEndFrame = 29;
		// Cross-variant frame reuse (both variants fire at frame 10) must PASS!
		Def.Variants[1].Notifies.Add({ TagCosmetic, 10 });

		UFluxPrimeStateConfiguration* StateCfg = NewObject<UFluxPrimeStateConfiguration>(Fixture.Package);
		StateCfg->StateData.AddDefaulted_GetRef().IdentityState = StateWalk;

		UFluxPrimeEntityConfiguration* Entity = NewObject<UFluxPrimeEntityConfiguration>(Fixture.Package);
		Entity->Identity = TEXT("MultiAnimTestEntity");
		Entity->StateIdentity = StateCfg;
		Entity->AnimationData = OutAnim;

		UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
		FFluxPrimeArchetypeEntityCatalog& Entry = Catalog->ArchetypeEntityCatalog.AddDefaulted_GetRef();
		Entry.EntityIdentity = Entity;
		Entry.TotalEntityOnPool = 4;

		OutSystems = NewObject<UFluxPrimeSystemsConfiguration>(Fixture.Package);
		{
			FInstancedStruct AnimSysFrag = FInstancedStruct::Make<FFluxPrimeAnimationSystem>();
			auto& AnimSys = AnimSysFrag.GetMutable<FFluxPrimeAnimationSystem>();
			auto& Cfg = *FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("DataTagConfig"))
				->ContainerPtrToValuePtr<FAnimationSystemDataTagConfig>(&AnimSys);
			FFluxPrimeAnimationRowConfig& Row = Cfg.PlaybackRows.AddDefaulted_GetRef();
			Row.ActiveClipIndex.EntityDataTag = TagClip;
			OutSystems->SystemFragments.Add(MoveTemp(AnimSysFrag));
		}
		{
			FInstancedStruct NotifyFactsFrag = FInstancedStruct::Make<FFluxPrimeDecouplingProgrammaticSystem>();
			auto& FactsSys = NotifyFactsFrag.GetMutable<FFluxPrimeDecouplingProgrammaticSystem>();
			FactsSys.AvailableOnLocalServer = true;
			FactsSys.AvailableOnLocalClient = true;
			FactsSys.bEmitProgrammaticConsumer = false;
			FactsSys.CosmeticNotifyTags.Add(TagCosmetic);
			FactsSys.GameplayNotifyTags.Add(TagGameplay);
			OutSystems->SystemFragments.Add(MoveTemp(NotifyFactsFrag));
		}

		OutManager = NewObject<UFluxPrimeModuleConfiguration>(Fixture.Package);
		{
			FInstancedStruct DataModFrag = FInstancedStruct::Make<FFluxPrimeDataModule>();
			auto& DataMod = DataModFrag.GetMutable<FFluxPrimeDataModule>();
			FindFProperty<FObjectPropertyBase>(FFluxPrimeBaseDataModule::StaticStruct(), TEXT("DataStoreIdentity"))
				->SetObjectPropertyValue_InContainer(&DataMod, OutDataStore);
			auto& DataCfg = *FindFProperty<FStructProperty>(FFluxPrimeDataModule::StaticStruct(), TEXT("DataTagConfig"))
				->ContainerPtrToValuePtr<FFluxPrimeDataModuleTagConfig>(&DataMod);
			FFluxPrimeAnimationRowConfig& Row = DataCfg.PlaybackRows.AddDefaulted_GetRef();
			Row.ActiveClipIndex.EntityDataTag = TagClip;
			OutManager->ModuleFragments.Add(MoveTemp(DataModFrag));
		}
		{
			FInstancedStruct SysModFrag = FInstancedStruct::Make<FFluxPrimeDecouplingSystemsModule>();
			SysModFrag.GetMutable<FFluxPrimeDecouplingSystemsModule>().SetSystemsConfiguration(OutSystems);
			OutManager->ModuleFragments.Add(MoveTemp(SysModFrag));
		}

		FFluxPrimeResolvedProfile Context;
		Context.ManagerConfiguration = OutManager;
		Context.DataStoreIdentity = OutDataStore;
		Context.SystemsConfiguration = OutSystems;
		Context.EntityCatalog = Catalog;
		return Context;
	};

	// 1. Valid Profile A + cross-variant same-frame notify reuse + NumFrames == 65,535 passes VAT & Playback checks!
	{
		UFluxPrimeAnimationData* Anim = nullptr;
		UFluxPrimeSystemsConfiguration* Systems = nullptr;
		UFluxPrimeDataStoreConfiguration* DataStore = nullptr;
		UFluxPrimeModuleConfiguration* Manager = nullptr;
		const FFluxPrimeResolvedProfile Ctx = BuildBaseProfile(Anim, Systems, DataStore, Manager);

		const FFluxPrimeValidationReport Report = FFluxPrimeValidationService::Validate(Ctx);
		TestFalse(TEXT("Cross-variant same-frame notify does not trigger VAT.NotifyOverlap"),
			HasCode(Report, TEXT("VAT.NotifyOverlap")));
		TestFalse(TEXT("NumFrames 65,535 passes frame budget"), HasCode(Report, TEXT("VAT.NumFramesOutOfRange")));
		TestFalse(TEXT("Valid Profile A passes Playback.PartialProfile"), HasCode(Report, TEXT("Playback.PartialProfile")));
		TestFalse(TEXT("Valid Profile A satisfies multi-variant Profile A requirement"), HasCode(Report, TEXT("Playback.ProfileARequired")));
	}

	// 2. Intra-clip overlap, bad weight, NumFrames = 65,536, >16 density, missing gameplay parity, VAT.FirstSample, gameplay reroll.
	{
		UFluxPrimeAnimationData* Anim = nullptr;
		UFluxPrimeSystemsConfiguration* Systems = nullptr;
		UFluxPrimeDataStoreConfiguration* DataStore = nullptr;
		UFluxPrimeModuleConfiguration* Manager = nullptr;
		const FFluxPrimeResolvedProfile Ctx = BuildBaseProfile(Anim, Systems, DataStore, Manager);

		Anim->NumFrames = 65536;
		Anim->DataAnimations[0].bRerollOnLoop = true;
		Anim->DataAnimations[0].Variants[0].Weight = 0.0f;
		Anim->DataAnimations[0].Variants[0].Notifies.Reset();
		Anim->DataAnimations[0].Variants[0].Notifies.Add({ TagGameplay, 0 });   // VAT.FirstSample
		Anim->DataAnimations[0].Variants[0].Notifies.Add({ TagCosmetic, 5 });
		Anim->DataAnimations[0].Variants[0].Notifies.Add({ TagCosmetic, 5 });   // Intra-clip overlap!
		for (int32 f = 6; f < 22; ++f)
		{
			Anim->DataAnimations[0].Variants[0].Notifies.Add({ TagCosmetic, f }); // >16 notifies -> VAT.NotifyDense
		}
		// Variant 1 omits TagGameplay -> VAT.GameplayEventMismatch!

		const FFluxPrimeValidationReport Report = FFluxPrimeValidationService::Validate(Ctx);
		TestTrue(TEXT("NumFrames 65,536 fails budget"), HasCode(Report, TEXT("VAT.NumFramesOutOfRange"), TEXT("NumFrames")));
		TestTrue(TEXT("Zero weight fails with nested path"), HasCode(Report, TEXT("VAT.VariantWeightInvalid"), TEXT("DataAnimations[0].Variants[0].Weight")));
		TestTrue(TEXT("Intra-clip overlap fails with nested path"), HasCode(Report, TEXT("VAT.NotifyOverlap"), TEXT("DataAnimations[0].Variants[0].Notifies[2]")));
		TestTrue(TEXT("Frame-0 gameplay notify emits VAT.FirstSample warning"), HasCode(Report, TEXT("VAT.FirstSample"), TEXT("DataAnimations[0].Variants[0].Notifies[0]")));
		TestTrue(TEXT(">16 notifies emits VAT.NotifyDense warning"), HasCode(Report, TEXT("VAT.NotifyDense"), TEXT("DataAnimations[0].Variants[0].Notifies")));
		TestTrue(TEXT("Missing gameplay event on variant 1 fails parity"), HasCode(Report, TEXT("VAT.GameplayEventMismatch"), TEXT("DataAnimations[0].Variants[1]")));
		TestTrue(TEXT("bRerollOnLoop on non-cosmetic state fails"), HasCode(Report, TEXT("VAT.RerollRequiresCosmetic"), TEXT("DataAnimations[0].bRerollOnLoop")));
	}

	// 3. Partial playback profile & generic FRotator vs FVector misbinding guard.
	{
		UFluxPrimeAnimationData* Anim = nullptr;
		UFluxPrimeSystemsConfiguration* Systems = nullptr;
		UFluxPrimeDataStoreConfiguration* DataStore = nullptr;
		UFluxPrimeModuleConfiguration* Manager = nullptr;
		const FFluxPrimeResolvedProfile Ctx = BuildBaseProfile(Anim, Systems, DataStore, Manager);

		// Make Animation PlaybackRows[0] a partial profile (ActiveClip + RestartSerial without Cycle/PendingSample).
		auto& AnimSys = Systems->SystemFragments[0].GetMutable<FFluxPrimeAnimationSystem>();
		auto& Cfg = *FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("DataTagConfig"))
			->ContainerPtrToValuePtr<FAnimationSystemDataTagConfig>(&AnimSys);
		Cfg.PlaybackRows[0].RestartSerial.EntityDataTag = TagSerial;

		// Add a generic system binding a Rotation field to an FVector schema column (even with ExpectedStructType == FVector!).
		const FGameplayTag VecTag = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Attack"));
		DataStore->DataConfigEditors.Add({ VecTag, TBaseStructure<FVector>::Get(), true });
		FInstancedStruct RotSysFrag = FInstancedStruct::Make<FFluxPrimeDecouplingProgrammaticSystem>();
		auto& RotSys = RotSysFrag.GetMutable<FFluxPrimeDecouplingProgrammaticSystem>();
		RotSys.AvailableOnLocalServer = true;
		RotSys.AvailableOnLocalClient = true;
		RotSys.bEmitProgrammaticConsumer = true;
		RotSys.ProgrammaticField = TEXT("EntityDataSnapshotPrevRotationConfig");
		RotSys.ProgrammaticConfig = { VecTag, TBaseStructure<FVector>::Get() };
		Systems->SystemFragments.Add(MoveTemp(RotSysFrag));

		const FFluxPrimeValidationReport Report = FFluxPrimeValidationService::Validate(Ctx);
		TestTrue(TEXT("Partial playback profile fails with nested path"),
			HasCode(Report, TEXT("Playback.PartialProfile"), TEXT("SystemFragments[0].DataTagConfig.PlaybackRows[0]")));
		TestTrue(TEXT("Rotation field bound to FVector fails generic Datastore.RotationTypeMismatch"),
			HasCode(Report, TEXT("Datastore.RotationTypeMismatch"), TEXT("EntityDataSnapshotPrevRotationConfig")));
	}

	TestFalse(TEXT("Multi-variant VAT & playback validation leaves package clean"), Fixture.Package->IsDirty());
	return true;
}

#endif
