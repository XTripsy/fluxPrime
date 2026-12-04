#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Authoring/FluxPrimeAuthoringService.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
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
				TestNotNull(TEXT("VAT asset resolves after reload"), AnimRef->Asset.TryLoad());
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
