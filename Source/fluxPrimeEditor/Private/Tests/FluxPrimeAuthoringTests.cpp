#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Authoring/FluxPrimeAuthoringService.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "ObjectTools.h"
#include "Editor.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Tests/FluxPrimeEditorTestUtils.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PackageTools.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Validation/FluxPrimeValidationService.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeDraftPathTest, "FluxPrime.Editor.Authoring.RejectInvalidPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeDraftPathTest::RunTest(const FString& Parameters)
{
	FFluxPrimeDraftRequest Request;
	Request.PackagePath = TEXT("/Engine/Forbidden");
	Request.Name = TEXT("Test");
	const auto Result = FFluxPrimeAuthoringService::CreateDraft(Request);
	TestFalse(TEXT("Cannot create outside host content"), Result.bSucceeded);
	TestFalse(TEXT("Rejection explains recovery"), Result.Error.IsEmpty());
	TestTrue(TEXT("No partial assets"), Result.CreatedAssets.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRegistrationContextTest, "FluxPrime.Editor.Authoring.RejectMissingContext",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeRegistrationContextTest::RunTest(const FString& Parameters)
{
	const auto Result = FFluxPrimeAuthoringService::Register({}, nullptr, 0);
	TestFalse(TEXT("Incomplete registration rejected"), Result.bSucceeded);
	TestFalse(TEXT("Rejection explains recovery"), Result.Error.IsEmpty());
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeDraftCreateTest, "FluxPrime.Editor.Authoring.CreateDraftReferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeDraftCreateTest::RunTest(const FString& Parameters)
{
	for (bool bVAT : {false, true})
	{
		FFluxPrimeDraftRequest Request;
		Request.PackagePath = TEXT("/Game/FluxPrimeAutomation");
		Request.Name = TEXT("Draft_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Request.bCreateVAT = bVAT;
		const auto Result = FFluxPrimeAuthoringService::CreateDraft(Request);
		TestTrue(TEXT("Draft created"), Result.bSucceeded);
		TestEqual(TEXT("Only requested assets created"), Result.CreatedAssets.Num(), bVAT ? 3 : 2);
		UFluxPrimeBaseEntityConfiguration* Identity = nullptr;
		for (UObject* Asset : Result.CreatedAssets)
		{
			if (auto* Candidate = Cast<UFluxPrimeBaseEntityConfiguration>(Asset)) Identity = Candidate;
		}
		if (TestNotNull(TEXT("Identity created"), Identity))
		{
			TestNotNull(TEXT("State assigned"), Identity->StateIdentity.Get());
			TArray<FFluxPrimeConfigReference> Refs;
			Identity->GetConfigurationReferences(Refs);
			const FFluxPrimeConfigReference* AnimRef = Refs.FindByPredicate([](const FFluxPrimeConfigReference& Ref)
			{
				return Ref.Slot == FName(TEXT("Animation"));
			});
			TestEqual(TEXT("VAT choice respected"), AnimRef && AnimRef->Asset.IsValid(), bVAT);
			TestTrue(TEXT("Identity package dirty"), Identity->GetOutermost()->IsDirty());
			const auto Collision = FFluxPrimeAuthoringService::CreateDraft(Request);
			TestFalse(TEXT("Collision rejected"), Collision.bSucceeded);
			TestTrue(TEXT("Collision creates nothing"), Collision.CreatedAssets.IsEmpty());
			TestTrue(TEXT("Existing identity retained"), IsValid(Identity));
		}
		ObjectTools::DeleteObjectsUnchecked(Result.CreatedAssets);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCatalogOverflowTest, "FluxPrime.Editor.Authoring.RejectCatalogOverflow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeCatalogOverflowTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FluxPrimeEditorTest::ConfigureValidManager(Fixture);
	UPackage* Package = NewObject<UPackage>(nullptr, *FString::Printf(
		TEXT("/Game/FluxPrimeAutomation/CatalogFull_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)), RF_Transient);
	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Package);
	for (int32 Index = 0; Index < 128; ++Index)
	{
		UFluxPrimeEditorTestIdentity* Identity = NewObject<UFluxPrimeEditorTestIdentity>(Package);
		Identity->Identity = *FString::Printf(TEXT("Archetype%d"), Index);
		FFluxPrimeArchetypeEntityCatalog Entry;
		Entry.EntityIdentity = Identity;
		Entry.TotalEntityOnPool = 1;
		Catalog->ArchetypeEntityCatalog.Add(Entry);
	}

	const FFluxPrimeResolvedProfile Context = FFluxPrimeConfigurationResolver::ResolveObjects(Fixture.Manager, Catalog);
	UFluxPrimeEntityCatalogConfiguration* Candidate = DuplicateObject<UFluxPrimeEntityCatalogConfiguration>(Catalog, GetTransientPackage());
	UFluxPrimeEditorTestIdentity* Overflow = NewObject<UFluxPrimeEditorTestIdentity>(Package);
	Overflow->Identity = TEXT("Overflow");
	FFluxPrimeArchetypeEntityCatalog Entry;
	Entry.EntityIdentity = Overflow;
	Entry.TotalEntityOnPool = 1;
	Candidate->ArchetypeEntityCatalog.Add(Entry);
	TestTrue(TEXT("Candidate reports the 129th ordinal limit"),
		FFluxPrimeValidationService::ValidateCandidateCatalog(Context, Candidate).Diagnostics.ContainsByPredicate(
			[](const FFluxPrimeDiagnostic& Diagnostic) { return Diagnostic.Code == TEXT("Catalog.TooManyEntries"); }));

	const auto Result = FFluxPrimeAuthoringService::Register(Context, Overflow, 1);
	TestFalse(TEXT("129th registration rejected"), Result.bSucceeded);
	TestEqual(TEXT("Rejected registration leaves the catalog unchanged"), Catalog->ArchetypeEntityCatalog.Num(), 128);
	Package->MarkAsGarbage();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRegistrationUndoTest, "FluxPrime.Editor.Authoring.RegistrationUndoRedo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeRegistrationUndoTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FluxPrimeEditorTest::ConfigureValidManager(Fixture);
	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);

	// The fixture manager's data module needs a complete schema, or unrelated consumer
	// errors would block registration before the candidate is examined. Native tag
	// registration is closed by the time automation runs, so reuse project tags.
	auto AddConsumer = [&Fixture](const TCHAR* TagName, UScriptStruct* Type, FFluxPrimeDataConfig& Config)
	{
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(TagName), false);
		checkf(Tag.IsValid(), TEXT("Project tag %s is missing; add it to DefaultGameplayTags.ini"), TagName);
		Config.EntityDataTag = Tag;
		Config.ExpectedStructType = Type;
		FFluxPrimeDataConfigEditor Editor;
		Editor.DataTag = Tag;
		Editor.StructType = Type;
		Editor.AvailableOnLocalClient = true;
		Fixture.DataStore->DataConfigEditors.Add(Editor);
	};
	if (FFluxPrimeEditorTestDataModule* Module = Fixture.Manager->ModuleFragments[0].GetMutablePtr<FFluxPrimeEditorTestDataModule>())
	{
		AddConsumer(TEXT("fluxPrime.Data.Crowds.EntityLocation"), TBaseStructure<FVector>::Get(), Module->TestDataConfig);
	}

	UPackage* CatalogPackage = NewObject<UPackage>(nullptr, *FString::Printf(
		TEXT("/Game/FluxPrimeAutomation/Catalog_%s"), *Suffix), RF_Transient);
	UPackage* ContentPackage = NewObject<UPackage>(nullptr, *FString::Printf(
		TEXT("/Game/FluxPrimeAutomation/Content_%s"), *Suffix), RF_Transient);
	UPackage* VATPackage = NewObject<UPackage>(nullptr, *FString::Printf(
		TEXT("/Game/FluxPrimeAutomation/VAT_%s"), *Suffix), RF_Transient);

	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(CatalogPackage);
	UFluxPrimeStateConfiguration* State = NewObject<UFluxPrimeStateConfiguration>(ContentPackage);
	UFluxPrimeAnimationData* VAT = NewObject<UFluxPrimeAnimationData>(VATPackage, TEXT("VAT"));
	VAT->SampleRate = 30.f;
	VAT->NumFrames = 1;
	auto& Bake = VAT->Animations.AddDefaulted_GetRef();
	Bake.StartFrame = Bake.EndFrame = 0;
	UFluxPrimeEditorTestIdentity* Identity = NewObject<UFluxPrimeEditorTestIdentity>(ContentPackage);
	Identity->Identity = TEXT("Undoable");
	Identity->Size = 1;
	Identity->StateIdentity = State;
	Identity->Mesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
	Identity->AnimationData = TSoftObjectPtr<UFluxPrimeAnimationData>(FSoftObjectPath(VAT));

	const FFluxPrimeResolvedProfile Context = FFluxPrimeConfigurationResolver::ResolveObjects(Fixture.Manager, Catalog);
	const auto Result = FFluxPrimeAuthoringService::Register(Context, Identity, 4);
	TestTrue(*FString::Printf(TEXT("Registration succeeds (%s)"), *Result.Error), Result.bSucceeded);
	TestEqual(TEXT("Catalog gains the entry"), Catalog->ArchetypeEntityCatalog.Num(), 1);

	if (Result.bSucceeded && GEditor)
	{
		TestTrue(TEXT("Registration is undoable"), GEditor->UndoTransaction());
		TestEqual(TEXT("Undo removes the catalog entry"), Catalog->ArchetypeEntityCatalog.Num(), 0);
		TestTrue(TEXT("Redo is available"), GEditor->RedoTransaction());
		TestEqual(TEXT("Redo restores the catalog entry"), Catalog->ArchetypeEntityCatalog.Num(), 1);
		TestTrue(TEXT("Redo keeps the same identity"),
			Catalog->ArchetypeEntityCatalog[0].EntityIdentity.Get() == Identity);
	}

	Catalog->ArchetypeEntityCatalog.Reset();
	CatalogPackage->MarkAsGarbage();
	ContentPackage->MarkAsGarbage();
	VATPackage->MarkAsGarbage();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeDraftPartialCollisionTest,
	"FluxPrime.Editor.Authoring.RollbackOnPartialCollision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeDraftPartialCollisionTest::RunTest(const FString& Parameters)
{
	const FString Folder = TEXT("/Game/FluxPrimeAutomation");
	const FString Name = TEXT("Rollback_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString VATPackageName = FPaths::Combine(Folder, TEXT("DA_") + Name + TEXT("_VAT"));

	// Occupy only the VAT destination so State and Identity stay free.
	UPackage* Occupied = NewObject<UPackage>(nullptr, *VATPackageName, RF_Transient);
	UFluxPrimeAnimationData* Placeholder = NewObject<UFluxPrimeAnimationData>(Occupied);

	FFluxPrimeDraftRequest Request;
	Request.PackagePath = Folder;
	Request.Name = Name;
	Request.bCreateVAT = true;
	const auto Result = FFluxPrimeAuthoringService::CreateDraft(Request);
	TestFalse(TEXT("One occupied destination rejects the whole draft"), Result.bSucceeded);
	TestTrue(TEXT("No State or Identity is left behind"), Result.CreatedAssets.IsEmpty());
	TestTrue(TEXT("Cleanup reports no leftover paths"), Result.RemainingPaths.IsEmpty());
	TestFalse(TEXT("The free State destination stays unused"),
		FPackageName::DoesPackageExist(FPaths::Combine(Folder, TEXT("DA_") + Name + TEXT("_State"))));
	TestTrue(TEXT("The occupied asset stays valid"), IsValid(Placeholder));

	Occupied->MarkAsGarbage();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationBoundsTest,
	"FluxPrime.Editor.Authoring.AnimationBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeAnimationBoundsTest::RunTest(const FString& Parameters)
{
	UFluxPrimeAnimationData* VAT = NewObject<UFluxPrimeAnimationData>();
	VAT->NumFrames = 20;
	VAT->Animations.SetNum(2);
	VAT->Animations[1].StartFrame = 10;
	VAT->Animations[1].EndFrame = 19;
	FFluxPrimeAnimationDefinition& State = VAT->DataAnimations.AddDefaulted_GetRef();
	TestTrue(TEXT("New definitions have no implicit clip"), VAT->GetEffectiveVariants(State).IsEmpty());
	State.Variants.SetNum(3);
	State.Variants[0].AnimationEndFrame = 8;
	State.Variants[1].AnimationIndex = 1;
	State.Variants[2].AnimationIndex = -3;
	State.Variants[2].AnimationStartFrame = 7;

	FEditPropertyChain Chain;
	Chain.AddTail(VAT->GetClass()->FindPropertyByName(TEXT("DataAnimations")));
	Chain.AddTail(State.StaticStruct()->FindPropertyByName(TEXT("Variants")));
	FProperty* Index = FFluxPrimeAnimationVariant::StaticStruct()->FindPropertyByName(TEXT("AnimationIndex"));
	Chain.AddTail(Index);
	Chain.SetActiveMemberPropertyNode(Chain.GetHead()->GetValue());
	Chain.SetActivePropertyNode(Index);
	FPropertyChangedEvent Event(Index);
	FPropertyChangedChainEvent Nested(Chain, Event);
	VAT->PostEditChangeChainProperty(Nested);
	TestEqual(TEXT("Frame zero is a valid one-frame clip"), State.Variants[0].AnimationEndFrame, 0);
	TestEqual(TEXT("Nested index refreshes start"), State.Variants[1].AnimationStartFrame, 10);
	TestEqual(TEXT("Nested index refreshes end"), State.Variants[1].AnimationEndFrame, 19);
	TestEqual(TEXT("Invalid reference retains diagnostic bounds"), State.Variants[2].AnimationStartFrame, 7);

	State.Variants.SetNum(2);
	State.Variants[1].Notifies.AddDefaulted_GetRef().AnimationNotifyFrame = 11;
	VAT->Animations[1].StartFrame = 13;
	VAT->RefreshAnimationBounds();
	TestEqual(TEXT("Explicit post-bake refresh"), State.Variants[1].AnimationStartFrame, 13);
	TestEqual(TEXT("Absolute notify stays put"), State.Variants[1].Notifies[0].AnimationNotifyFrame, 11);
	VAT->Animations[1].EndFrame = VAT->NumFrames;
	VAT->RefreshAnimationBounds();
	TestEqual(TEXT("Out-of-atlas bake cannot overwrite cache"), State.Variants[1].AnimationEndFrame, 19);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeDraftPersistenceTest,
	"FluxPrime.Editor.Authoring.DraftPersistsAfterReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeDraftPersistenceTest::RunTest(const FString& Parameters)
{
	const FString FolderName = TEXT("FluxPrimeAutomationPersistence_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString ScratchSetting = FPlatformMisc::GetEnvironmentVariable(TEXT("FLUXPRIME_SCRATCH_CONTENT"));
	const FString ScratchRoot = FPaths::ConvertRelativePathToFull(
		ScratchSetting.IsEmpty() ? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("FluxPrimeScratchContent")) : ScratchSetting);
	const FString MountRoot = TEXT("/Game/FluxPrimeScratch/");
	const FString PackagePath = MountRoot + FolderName;
	const FString AbsoluteDirectory = FPaths::Combine(ScratchRoot, FolderName);
	if (!TestFalse(TEXT("Persistence fixtures must not write beneath project Content"),
		FPaths::IsUnderDirectory(AbsoluteDirectory, FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()))))
	{
		return false;
	}
	IFileManager::Get().MakeDirectory(*AbsoluteDirectory, true);
	FPackageName::RegisterMountPoint(MountRoot, ScratchRoot + TEXT("/"));

	TArray<UPackage*> Packages;
	TArray<FString> PackageNames;
	auto Cleanup = [&AbsoluteDirectory, &PackageNames, &MountRoot, &ScratchRoot]()
	{
		// Reload replaces the package objects, so resolve them by name instead of
		// keeping pointers across ReloadPackages. Unload releases the mapped files.
		TArray<UPackage*> Loaded;
		for (const FString& Name : PackageNames)
		{
			if (UPackage* Package = FindPackage(nullptr, *Name)) Loaded.Add(Package);
		}
		if (!Loaded.IsEmpty())
		{
			FText UnloadError;
			UPackageTools::UnloadPackages(Loaded, UnloadError, true);
		}
		CollectGarbage(RF_NoFlags);
		IFileManager::Get().DeleteDirectory(*AbsoluteDirectory, false, true);
		FPackageName::UnRegisterMountPoint(MountRoot, ScratchRoot + TEXT("/"));
	};

	FFluxPrimeDraftRequest Request;
	Request.PackagePath = PackagePath;
	Request.Name = TEXT("Persisted");
	Request.bCreateVAT = true;
	const auto Result = FFluxPrimeAuthoringService::CreateDraft(Request);
	if (!TestTrue(*FString::Printf(TEXT("Draft created for persistence (%s)"), *Result.Error), Result.bSucceeded))
	{
		Cleanup();
		return true;
	}

	UFluxPrimeBaseEntityConfiguration* Identity = nullptr;
	UFluxPrimeStateConfiguration* State = nullptr;
	UFluxPrimeAnimationData* VAT = nullptr;
	for (UObject* Asset : Result.CreatedAssets)
	{
		if (!Identity) Identity = Cast<UFluxPrimeBaseEntityConfiguration>(Asset);
		if (!State) State = Cast<UFluxPrimeStateConfiguration>(Asset);
		if (!VAT) VAT = Cast<UFluxPrimeAnimationData>(Asset);
	}
	if (!TestNotNull(TEXT("Identity exists"), Identity) || !TestNotNull(TEXT("State exists"), State) ||
		!TestNotNull(TEXT("VAT exists"), VAT))
	{
		Cleanup();
		return true;
	}

	// Serialize through the old superclass path, before the animation version existed.
	UFluxPrimeAnimationData* Source = NewObject<UFluxPrimeAnimationData>();
	Source->DataAnimations.SetNum(2);
	FFluxPrimeAnimationDefinition& Legacy = Source->DataAnimations[0];
	Legacy.StateTag = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"));
	Legacy.AnimationIndex = -2;
	Legacy.AnimationStartFrame = 12;
	Legacy.AnimationEndFrame = 35;
	Legacy.AnimationForceNotify = true;
	Legacy.Notifies.SetNum(2);
	Legacy.Notifies[0].AnimationNotifyTag = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead"));
	Legacy.Notifies[0].AnimationNotifyFrame = 31;
	Legacy.Notifies[1].AnimationNotifyTag = Legacy.StateTag;
	Legacy.Notifies[1].AnimationNotifyFrame = 17;
	FFluxPrimeAnimationDefinition& Populated = Source->DataAnimations[1];
	Populated.bRerollOnLoop = true;
	Populated.Variants.SetNum(2);
	Populated.Variants[1].AnimationIndex = 200;
	Populated.Variants[1].Weight = 3.f;
	TArray<uint8> Bytes;
	FObjectWriter Writer(Bytes);
	Writer.SetIsPersistent(true);
	Source->UAnimToTextureDataAsset::Serialize(Writer);

	TArray<FFluxPrimeAnimationDefinition> Expected = Source->DataAnimations;
	FFluxPrimeAnimationVariant& Clip = Expected[0].Variants.AddDefaulted_GetRef();
	Clip.AnimationIndex = -2;
	Clip.AnimationStartFrame = 12;
	Clip.AnimationEndFrame = 35;
	Clip.Weight = 1.f;
	Clip.Notifies = Legacy.Notifies;
	auto CheckDefinitions = [this, &Expected](const UFluxPrimeAnimationData* Asset)
	{
		if (!TestEqual(TEXT("Definition count preserved"), Asset->DataAnimations.Num(), Expected.Num())) return;
		for (int32 I = 0; I < Expected.Num(); ++I)
		{
			TestTrue(*FString::Printf(TEXT("Definition %d retains every field and notify in order"), I),
				FFluxPrimeAnimationDefinition::StaticStruct()->CompareScriptStruct(&Expected[I], &Asset->DataAnimations[I], 0));
		}
		TestFalse(TEXT("Load leaves package clean"), Asset->GetPackage()->IsDirty());
	};
	for (int32 Load = 0; Load < 2; ++Load)
	{
		UPackage* Package = CreatePackage(nullptr);
		UFluxPrimeAnimationData* Copy = NewObject<UFluxPrimeAnimationData>(Package);
		Copy->SetFlags(RF_WasLoaded | RF_NeedPostLoad);
		FObjectReader Reader(Bytes);
		Reader.SetIsPersistent(true);
		Reader.SetCustomVersions(Writer.GetCustomVersions());
		Copy->Serialize(Reader);
		TestFalse(TEXT("Legacy archive reads"), Reader.IsError());
		Copy->ConditionalPostLoad();
		CheckDefinitions(Copy);
		VAT->DataAnimations = Copy->DataAnimations;
	}
	// Manually save a migrated copy alongside a deliberately cleared current definition.
	VAT->DataAnimations.Add(Legacy);
	Expected.Add(Legacy);

	auto SaveAsset = [](UObject* Asset)
	{
		UPackage* Package = Asset->GetOutermost();
		const FString Filename = FPackageName::LongPackageNameToFilename(
			Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.SaveFlags = SAVE_NoError;
		return UPackage::SavePackage(Package, Asset, *Filename, Args);
	};
	const bool bSaved = SaveAsset(State) && SaveAsset(VAT) && SaveAsset(Identity);
	TestTrue(TEXT("Draft assets save to disk"), bSaved);

	const FString IdentityPath = Identity->GetPathName();
	const UClass* ExpectedIdentityClass = Identity->GetClass();
	const FString StatePackageName = State->GetOutermost()->GetName();
	const FString VATPackageName = VAT->GetOutermost()->GetName();
	// Dirty the live object so a reload must overwrite it with the saved value.
	Identity->Size = 12345;

	Packages.Add(Identity->GetOutermost());
	Packages.Add(State->GetOutermost());
	Packages.Add(VAT->GetOutermost());
	for (UPackage* Package : Packages) PackageNames.Add(Package->GetName());
	Identity = nullptr;
	State = nullptr;
	VAT = nullptr;

	FText ReloadError;
	const bool bReloaded = UPackageTools::ReloadPackages(Packages, ReloadError,
		UPackageTools::EReloadPackagesInteractionMode::AssumePositive);
	TestTrue(*FString::Printf(TEXT("Draft packages reload from disk (%s)"), *ReloadError.ToString()), bReloaded);

	if (bReloaded)
	{
		UFluxPrimeBaseEntityConfiguration* Reloaded = FindObject<UFluxPrimeBaseEntityConfiguration>(nullptr, *IdentityPath);
		if (TestNotNull(TEXT("Identity comes back after reload"), Reloaded))
		{
			TestTrue(TEXT("Draft keeps its concrete identity class"), Reloaded->GetClass() == ExpectedIdentityClass);
			TestEqual(TEXT("Saved size wins over the in-memory edit"), Reloaded->Size, 0);

			TArray<FFluxPrimeConfigReference> Refs;
			Reloaded->GetConfigurationReferences(Refs);
			const FFluxPrimeConfigReference* AnimRef = Refs.FindByPredicate([](const FFluxPrimeConfigReference& Ref)
			{
				return Ref.Slot == FName(TEXT("Animation"));
			});
			if (TestNotNull(TEXT("Animation reference slot survives reload"), AnimRef))
			{
				TestTrue(TEXT("VAT link survives reload"), AnimRef->Asset.IsValid());
				TestEqual(TEXT("VAT link targets the saved package"),
					AnimRef->Asset.GetLongPackageName(), VATPackageName);
				auto* ReloadedVAT = Cast<UFluxPrimeAnimationData>(AnimRef->Asset.TryLoad());
				if (TestNotNull(TEXT("VAT asset resolves after reload"), ReloadedVAT))
				{
					CheckDefinitions(ReloadedVAT);
					if (ReloadedVAT->DataAnimations.Num() == 3)
					{
						TestTrue(TEXT("Current empty definition does not resurrect legacy data"),
							ReloadedVAT->GetEffectiveVariants(ReloadedVAT->DataAnimations.Last()).IsEmpty());
					}
				}
			}

			TestNotNull(TEXT("State link survives reload"), Reloaded->StateIdentity.Get());
			if (Reloaded->StateIdentity)
			{
				TestEqual(TEXT("State link targets the saved package"),
					Reloaded->StateIdentity->GetOutermost()->GetName(), StatePackageName);
			}
		}
	}

	Cleanup();
	return true;
}
#endif
