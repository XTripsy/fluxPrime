#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Authoring/FluxPrimeAssetFactory.h"
#include "Authoring/FluxPrimeAuthoringMenus.h"
#include "Authoring/FluxPrimeAuthoringService.h"
#include "AssetToolsModule.h"
#include "ContentBrowserMenuContexts.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "IAssetTools.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ScopeExit.h"
#include "ObjectTools.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "ToolMenu.h"
#include "ToolMenus.h"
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
		TestEqual(TEXT("Only requested assets created"), Result.CreatedAssets.Num(), bVAT ? 7 : 2);
		UFluxPrimeBaseEntityConfiguration* Identity = nullptr;
		UFluxPrimeAnimationData* VAT = nullptr;
		UMaterialInstanceConstant* MI = nullptr;
		TArray<UTexture2D*> Textures;
		for (UObject* Asset : Result.CreatedAssets)
		{
			if (auto* Candidate = Cast<UFluxPrimeBaseEntityConfiguration>(Asset)) Identity = Candidate;
			else if (auto* CandidateVAT = Cast<UFluxPrimeAnimationData>(Asset)) VAT = CandidateVAT;
			else if (auto* CandidateMI = Cast<UMaterialInstanceConstant>(Asset)) MI = CandidateMI;
			else if (auto* CandidateTex = Cast<UTexture2D>(Asset)) Textures.Add(CandidateTex);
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

			if (bVAT && TestNotNull(TEXT("VAT DataAsset created"), VAT) && TestNotNull(TEXT("VAT MI created"), MI))
			{
				TestEqual(TEXT("Three placeholder VAT textures created"), Textures.Num(), 3);
				TestEqual(TEXT("VAT DataAsset lives in PackagePath"),
					VAT->GetOutermost()->GetName(), Request.PackagePath / (TEXT("DA_") + Request.Name + TEXT("_VAT")));
				TestEqual(TEXT("VAT MI lives in PackagePath/VAT/LOD0"),
					MI->GetOutermost()->GetName(), (Request.PackagePath / TEXT("VAT/LOD0")) / (TEXT("MI_") + Request.Name + TEXT("_VAT_LOD0")));
				TestEqual(TEXT("VAT mode defaults to Bone"), VAT->Mode, EAnimToTextureMode::Bone);
				TestNotNull(TEXT("BonePositionTexture wired"), VAT->BonePositionTexture.Get());
				TestNotNull(TEXT("BoneRotationTexture wired"), VAT->BoneRotationTexture.Get());
				TestNotNull(TEXT("BoneWeightTexture wired"), VAT->BoneWeightTexture.Get());
				TestEqual(TEXT("BonePositionTexture path in VAT subfolder"),
					VAT->BonePositionTexture.ToSoftObjectPath().GetLongPackageName(),
					(Request.PackagePath / TEXT("VAT")) / (TEXT("TX_") + Request.Name + TEXT("_BonePosition")));
				TestEqual(TEXT("BoneRotationTexture path in VAT subfolder"),
					VAT->BoneRotationTexture.ToSoftObjectPath().GetLongPackageName(),
					(Request.PackagePath / TEXT("VAT")) / (TEXT("TX_") + Request.Name + TEXT("_BoneRotation")));
				TestEqual(TEXT("BoneWeightTexture path in VAT/LOD0 subfolder"),
					VAT->BoneWeightTexture.ToSoftObjectPath().GetLongPackageName(),
					(Request.PackagePath / TEXT("VAT/LOD0")) / (TEXT("TX_") + Request.Name + TEXT("_BoneWeight_LOD0")));
				TestEqual(TEXT("One TargetMaterialInstance wired"), VAT->TargetMaterialInstances.Num(), 1);
				if (VAT->TargetMaterialInstances.Num() == 1)
				{
					TestEqual(TEXT("TargetMaterialInstances[0] points to MI"), VAT->TargetMaterialInstances[0].Get(), MI);
				}
			}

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
	const TArray<FString> RelativeCollisionPaths = {
		TEXT("DA_%s_VAT"),
		TEXT("VAT/TX_%s_BonePosition"),
		TEXT("VAT/LOD0/TX_%s_BoneWeight_LOD0"),
		TEXT("VAT/LOD0/MI_%s_VAT_LOD0")
	};

	for (const FString& Pattern : RelativeCollisionPaths)
	{
		const FString Name = TEXT("Rollback_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString OccupiedPackageName = FPaths::Combine(Folder, Pattern.Replace(TEXT("%s"), *Name));

		UPackage* Occupied = NewObject<UPackage>(nullptr, *OccupiedPackageName, RF_Transient);
		UFluxPrimeAnimationData* Placeholder = NewObject<UFluxPrimeAnimationData>(Occupied);

		FFluxPrimeDraftRequest Request;
		Request.PackagePath = Folder;
		Request.Name = Name;
		Request.bCreateVAT = true;
		const auto Result = FFluxPrimeAuthoringService::CreateDraft(Request);
		TestFalse(*FString::Printf(TEXT("Occupied destination (%s) rejects the whole draft"), *OccupiedPackageName), Result.bSucceeded);
		TestTrue(TEXT("No partial assets are left behind"), Result.CreatedAssets.IsEmpty());
		TestTrue(TEXT("Cleanup reports no leftover paths"), Result.RemainingPaths.IsEmpty());
		TestFalse(TEXT("The free State destination stays unused"),
			FPackageName::DoesPackageExist(FPaths::Combine(Folder, TEXT("DA_") + Name + TEXT("_State"))));
		TestFalse(TEXT("The free Identity destination stays unused"),
			FPackageName::DoesPackageExist(FPaths::Combine(Folder, TEXT("DA_") + Name + TEXT("_Identity"))));
		TestTrue(TEXT("The occupied asset stays valid"), IsValid(Placeholder));

		Occupied->MarkAsGarbage();
	}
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
	TestEqual(TEXT("All 7 draft + VAT bundle assets created"), Result.CreatedAssets.Num(), 7);

	UFluxPrimeBaseEntityConfiguration* Identity = nullptr;
	UFluxPrimeStateConfiguration* State = nullptr;
	UFluxPrimeAnimationData* VAT = nullptr;
	UMaterialInstanceConstant* MI = nullptr;
	TArray<UTexture2D*> Textures;
	for (UObject* Asset : Result.CreatedAssets)
	{
		if (!Identity) Identity = Cast<UFluxPrimeBaseEntityConfiguration>(Asset);
		if (!State) State = Cast<UFluxPrimeStateConfiguration>(Asset);
		if (!VAT) VAT = Cast<UFluxPrimeAnimationData>(Asset);
		if (!MI) MI = Cast<UMaterialInstanceConstant>(Asset);
		if (auto* Tex = Cast<UTexture2D>(Asset)) Textures.Add(Tex);
	}
	if (!TestNotNull(TEXT("Identity exists"), Identity) || !TestNotNull(TEXT("State exists"), State) ||
		!TestNotNull(TEXT("VAT exists"), VAT) || !TestNotNull(TEXT("MI exists"), MI) ||
		!TestEqual(TEXT("3 textures exist"), Textures.Num(), 3))
	{
		Cleanup();
		return true;
	}

	auto SaveAsset = [](UObject* Asset)
	{
		UPackage* Package = Asset->GetOutermost();
		const FString Filename = FPackageName::LongPackageNameToFilename(
			Package->GetName(), FPackageName::GetAssetPackageExtension());
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.SaveFlags = SAVE_NoError;
		return UPackage::SavePackage(Package, Asset, *Filename, Args);
	};
	bool bSaved = true;
	for (UObject* Asset : Result.CreatedAssets)
	{
		bSaved = SaveAsset(Asset) && bSaved;
	}
	TestTrue(TEXT("All 7 draft + VAT assets save to disk"), bSaved);

	const FString IdentityPath = Identity->GetPathName();
	const FString VATPath = VAT->GetPathName();
	const UClass* ExpectedIdentityClass = Identity->GetClass();
	const FString StatePackageName = State->GetOutermost()->GetName();
	const FString VATPackageName = VAT->GetOutermost()->GetName();
	const FString MIPackageName = MI->GetOutermost()->GetName();
	const FString BonePosPackageName = VAT->BonePositionTexture.ToSoftObjectPath().GetLongPackageName();
	const FString BoneRotPackageName = VAT->BoneRotationTexture.ToSoftObjectPath().GetLongPackageName();
	const FString BoneWeightPackageName = VAT->BoneWeightTexture.ToSoftObjectPath().GetLongPackageName();
	// Dirty the live object so a reload must overwrite it with the saved value.
	Identity->Size = 12345;

	for (UObject* Asset : Result.CreatedAssets)
	{
		UPackage* Package = Asset->GetOutermost();
		Packages.AddUnique(Package);
		PackageNames.AddUnique(Package->GetName());
	}
	Identity = nullptr;
	State = nullptr;
	VAT = nullptr;
	MI = nullptr;
	Textures.Reset();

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

		UFluxPrimeAnimationData* ReloadedVAT = FindObject<UFluxPrimeAnimationData>(nullptr, *VATPath);
		if (TestNotNull(TEXT("VAT DataAsset comes back after reload"), ReloadedVAT))
		{
			TestEqual(TEXT("BonePositionTexture link survives reload"),
				ReloadedVAT->BonePositionTexture.ToSoftObjectPath().GetLongPackageName(), BonePosPackageName);
			TestNotNull(TEXT("BonePositionTexture loads after reload"), ReloadedVAT->BonePositionTexture.LoadSynchronous());
			TestEqual(TEXT("BoneRotationTexture link survives reload"),
				ReloadedVAT->BoneRotationTexture.ToSoftObjectPath().GetLongPackageName(), BoneRotPackageName);
			TestNotNull(TEXT("BoneRotationTexture loads after reload"), ReloadedVAT->BoneRotationTexture.LoadSynchronous());
			TestEqual(TEXT("BoneWeightTexture link survives reload"),
				ReloadedVAT->BoneWeightTexture.ToSoftObjectPath().GetLongPackageName(), BoneWeightPackageName);
			TestNotNull(TEXT("BoneWeightTexture loads after reload"), ReloadedVAT->BoneWeightTexture.LoadSynchronous());
			TestEqual(TEXT("TargetMaterialInstances count survives reload"), ReloadedVAT->TargetMaterialInstances.Num(), 1);
			if (ReloadedVAT->TargetMaterialInstances.Num() == 1)
			{
				TestEqual(TEXT("TargetMaterialInstances[0] targets saved MI package"),
					ReloadedVAT->TargetMaterialInstances[0].ToSoftObjectPath().GetLongPackageName(), MIPackageName);
				TestNotNull(TEXT("TargetMaterialInstances[0] loads after reload"),
					ReloadedVAT->TargetMaterialInstances[0].LoadSynchronous());
			}
		}
	}

	Cleanup();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCreateVATBundleTest,
	"FluxPrime.Editor.Authoring.CreateVATBundle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeCreateVATBundleTest::RunTest(const FString& Parameters)
{
	UFluxPrimeEditorSettings* Settings = GetMutableDefault<UFluxPrimeEditorSettings>();
	if (!TestNotNull(TEXT("Editor settings CDO is available"), Settings))
	{
		return false;
	}
	const TSoftObjectPtr<UMaterialInterface> SavedDefaultBase = Settings->DefaultVATBaseMaterial;
	ON_SCOPE_EXIT
	{
		Settings->DefaultVATBaseMaterial = SavedDefaultBase;
	};

	const FSoftObjectPath EngineBaseMaterialPath(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UMaterialInterface* EngineBaseMaterial = Cast<UMaterialInterface>(EngineBaseMaterialPath.TryLoad());
	TestNotNull(TEXT("Engine BasicShapeMaterial loads for explicit override test"), EngineBaseMaterial);

	// 1. Subfolder mode with explicit valid BaseMaterialOverride
	{
		FFluxPrimeVATBundleRequest Request;
		Request.PackagePath = TEXT("/Game/FluxPrimeAutomation");
		Request.Name = TEXT("VATSub_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Request.bUseVATSubfolder = true;
		Request.BaseMaterialOverride = EngineBaseMaterial;

		const FFluxPrimeAuthoringResult Result = FFluxPrimeAuthoringService::CreateVATBundle(Request);
		ON_SCOPE_EXIT
		{
			if (!Result.CreatedAssets.IsEmpty())
			{
				ObjectTools::DeleteObjectsUnchecked(Result.CreatedAssets);
			}
		};

		TestTrue(*FString::Printf(TEXT("Subfolder VAT bundle succeeds (%s)"), *Result.Error), Result.bSucceeded);
		TestTrue(TEXT("No warnings with valid explicit override"), Result.Warnings.IsEmpty());
		TestEqual(TEXT("Exactly 5 assets created"), Result.CreatedAssets.Num(), 5);

		UFluxPrimeAnimationData* VAT = nullptr;
		UMaterialInstanceConstant* MI = nullptr;
		TArray<UTexture2D*> Textures;
		for (UObject* Asset : Result.CreatedAssets)
		{
			if (auto* CandidateVAT = Cast<UFluxPrimeAnimationData>(Asset)) VAT = CandidateVAT;
			else if (auto* CandidateMI = Cast<UMaterialInstanceConstant>(Asset)) MI = CandidateMI;
			else if (auto* CandidateTex = Cast<UTexture2D>(Asset)) Textures.Add(CandidateTex);
		}

		TestEqual(TEXT("3 textures created"), Textures.Num(), 3);
		for (UTexture2D* Tex : Textures)
		{
			TestEqual(TEXT("Placeholder format is TSF_RGBA16F"), Tex->Source.GetFormat(), ETextureSourceFormat::TSF_RGBA16F);
			TestEqual(TEXT("Placeholder width is 1"), Tex->Source.GetSizeX(), static_cast<int64>(1));
			TestEqual(TEXT("Placeholder height is 1"), Tex->Source.GetSizeY(), static_cast<int64>(1));
			TestFalse(TEXT("Placeholder SRGB is false"), Tex->SRGB);
			TestEqual(TEXT("Placeholder has no mipmaps"), Tex->MipGenSettings.GetValue(), TMGS_NoMipmaps);
			TestEqual(TEXT("Placeholder uses nearest filter"), Tex->Filter.GetValue(), TF_Nearest);
			TestEqual(TEXT("Placeholder uses TC_HDR compression"), Tex->CompressionSettings.GetValue(), TC_HDR);
			TestTrue(TEXT("Texture lives in VAT subfolder"),
				Tex->GetOutermost()->GetName().StartsWith(Request.PackagePath / TEXT("VAT") + TEXT("/")));
		}

		if (TestNotNull(TEXT("MI created"), MI))
		{
			TestEqual(TEXT("MI parent matches BaseMaterialOverride"), MI->Parent.Get(), EngineBaseMaterial);
			TestEqual(TEXT("MI lives in VAT/LOD0 subfolder"),
				MI->GetOutermost()->GetName(), (Request.PackagePath / TEXT("VAT/LOD0")) / (TEXT("MI_") + Request.Name + TEXT("_VAT_LOD0")));
		}

		if (TestNotNull(TEXT("VAT DataAsset created"), VAT))
		{
			TestEqual(TEXT("VAT DataAsset lives in PackagePath"),
				VAT->GetOutermost()->GetName(), Request.PackagePath / (TEXT("DA_") + Request.Name + TEXT("_VAT")));
			TestEqual(TEXT("VAT Mode is Bone"), VAT->Mode, EAnimToTextureMode::Bone);
			TestNotNull(TEXT("BonePositionTexture wired"), VAT->BonePositionTexture.Get());
			TestNotNull(TEXT("BoneRotationTexture wired"), VAT->BoneRotationTexture.Get());
			TestNotNull(TEXT("BoneWeightTexture wired"), VAT->BoneWeightTexture.Get());
			TestEqual(TEXT("BonePositionTexture lives directly in VAT subfolder"),
				VAT->BonePositionTexture.ToSoftObjectPath().GetLongPackageName(),
				(Request.PackagePath / TEXT("VAT")) / (TEXT("TX_") + Request.Name + TEXT("_BonePosition")));
			TestEqual(TEXT("BoneRotationTexture lives directly in VAT subfolder"),
				VAT->BoneRotationTexture.ToSoftObjectPath().GetLongPackageName(),
				(Request.PackagePath / TEXT("VAT")) / (TEXT("TX_") + Request.Name + TEXT("_BoneRotation")));
			TestEqual(TEXT("BoneWeightTexture lives in VAT/LOD0 subfolder"),
				VAT->BoneWeightTexture.ToSoftObjectPath().GetLongPackageName(),
				(Request.PackagePath / TEXT("VAT/LOD0")) / (TEXT("TX_") + Request.Name + TEXT("_BoneWeight_LOD0")));
			TestEqual(TEXT("TargetMaterialInstances wired"), VAT->TargetMaterialInstances.Num(), 1);
			if (VAT->TargetMaterialInstances.Num() == 1)
			{
				TestEqual(TEXT("TargetMaterialInstances[0] is MI"), VAT->TargetMaterialInstances[0].Get(), MI);
			}
		}
	}

	// 2. Flat mode (bUseVATSubfolder = false)
	{
		FFluxPrimeVATBundleRequest Request;
		Request.PackagePath = TEXT("/Game/FluxPrimeAutomation");
		Request.Name = TEXT("VATFlat_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Request.bUseVATSubfolder = false;
		Request.BaseMaterialOverride = EngineBaseMaterial;

		const FFluxPrimeAuthoringResult Result = FFluxPrimeAuthoringService::CreateVATBundle(Request);
		ON_SCOPE_EXIT
		{
			if (!Result.CreatedAssets.IsEmpty())
			{
				ObjectTools::DeleteObjectsUnchecked(Result.CreatedAssets);
			}
		};

		TestTrue(*FString::Printf(TEXT("Flat VAT bundle succeeds (%s)"), *Result.Error), Result.bSucceeded);
		TestEqual(TEXT("Exactly 5 assets created in flat mode"), Result.CreatedAssets.Num(), 5);
		for (UObject* Asset : Result.CreatedAssets)
		{
			const FString PackageFolder = FPackageName::GetLongPackagePath(Asset->GetOutermost()->GetName());
			TestEqual(TEXT("Flat mode places all assets directly in PackagePath"), PackageFolder, Request.PackagePath);
		}
	}

	// 3. Missing DefaultVATBaseMaterial gracefully creates unparented MI + warning
	{
		Settings->DefaultVATBaseMaterial = TSoftObjectPtr<UMaterialInterface>(
			FSoftObjectPath(TEXT("/Game/FluxPrimeAutomation/DoesNotExist/M_MissingBase.M_MissingBase")));

		FFluxPrimeVATBundleRequest Request;
		Request.PackagePath = TEXT("/Game/FluxPrimeAutomation");
		Request.Name = TEXT("VATWarn_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Request.bUseVATSubfolder = true;

		const FFluxPrimeAuthoringResult Result = FFluxPrimeAuthoringService::CreateVATBundle(Request);
		ON_SCOPE_EXIT
		{
			if (!Result.CreatedAssets.IsEmpty())
			{
				ObjectTools::DeleteObjectsUnchecked(Result.CreatedAssets);
			}
		};

		TestTrue(*FString::Printf(TEXT("Missing default base degrades gracefully (%s)"), *Result.Error), Result.bSucceeded);
		TestEqual(TEXT("5 assets created despite missing default base"), Result.CreatedAssets.Num(), 5);
		TestFalse(TEXT("Warning emitted when default base is missing"), Result.Warnings.IsEmpty());

		UMaterialInstanceConstant* MI = nullptr;
		for (UObject* Asset : Result.CreatedAssets)
		{
			if (auto* CandidateMI = Cast<UMaterialInstanceConstant>(Asset)) MI = CandidateMI;
		}
		if (TestNotNull(TEXT("Unparented MI created"), MI))
		{
			TestNull(TEXT("MI Parent is null when default base is missing"), MI->Parent.Get());
		}
	}

	// 4. Unloadable explicit BaseMaterialOverride fails cleanly with zero assets created
	{
		FFluxPrimeVATBundleRequest Request;
		Request.PackagePath = TEXT("/Game/FluxPrimeAutomation");
		Request.Name = TEXT("VATFail_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Request.bUseVATSubfolder = true;
		Request.BaseMaterialOverride = TSoftObjectPtr<UMaterialInterface>(
			FSoftObjectPath(TEXT("/Game/FluxPrimeAutomation/DoesNotExist/M_MissingOverride.M_MissingOverride")));

		const FFluxPrimeAuthoringResult Result = FFluxPrimeAuthoringService::CreateVATBundle(Request);
		TestFalse(TEXT("Unloadable explicit override fails"), Result.bSucceeded);
		TestFalse(TEXT("Error explains missing override"), Result.Error.IsEmpty());
		TestTrue(TEXT("No assets created on override failure"), Result.CreatedAssets.IsEmpty());
		TestFalse(TEXT("No DA_*_VAT package exists"),
			FPackageName::DoesPackageExist(Request.PackagePath / (TEXT("DA_") + Request.Name + TEXT("_VAT"))));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeDraftMultiLODStaticMeshAndRollbackTest,
	"FluxPrime.Editor.Authoring.DraftMultiLODStaticMeshAndCollision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeDraftMultiLODStaticMeshAndRollbackTest::RunTest(const FString& Parameters)
{
	UStaticMesh* EngineCube = Cast<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")).TryLoad());
	UMaterialInterface* EngineBase = Cast<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")).TryLoad());
	if (!TestNotNull(TEXT("Engine Cube loads"), EngineCube) || !TestNotNull(TEXT("Engine BasicShapeMaterial loads"), EngineBase))
	{
		return false;
	}

	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* FixturePkg = CreatePackage(*FString::Printf(TEXT("/Game/FluxPrimeAutomation/DraftMultiLODFix_%s"), *Suffix));
	FixturePkg->AddToRoot();
	ON_SCOPE_EXIT
	{
		if (FixturePkg)
		{
			FixturePkg->SetDirtyFlag(false);
			FixturePkg->RemoveFromRoot();
			FixturePkg->MarkAsGarbage();
		}
	};

	UStaticMesh* MultiLODMesh = DuplicateObject<UStaticMesh>(EngineCube, FixturePkg, TEXT("SM_SuppliedMulti"));
	MultiLODMesh->SetNumSourceModels(3);
	MultiLODMesh->GetSourceModel(0).ScreenSize = 1.0f;
	MultiLODMesh->GetSourceModel(1).ScreenSize = 0.5f;
	MultiLODMesh->GetSourceModel(2).ScreenSize = 0.15f;

	const FString Folder = TEXT("/Game/FluxPrimeAutomation");

	// 1. Multi-LOD StaticMesh + bLastLODDisableWPO creates full VAT/LOD0..2/, syncs StaticMesh to BOTH DA_*_VAT and DA_*_Identity, and wires all 3 slots even with empty AnimSequences.
	{
		FFluxPrimeDraftRequest Request;
		Request.PackagePath = Folder;
		Request.Name = TEXT("MultiDraft_") + Suffix;
		Request.bCreateVAT = true;
		Request.bUseVATSubfolder = true;
		Request.VATBaseMaterialOverride = EngineBase;
		Request.StaticMesh = MultiLODMesh;
		Request.bLastLODDisableWPO = true;
		Request.StaticLODBaseMaterial = EngineBase;
		Request.bAutoBakeVAT = false;

		const FFluxPrimeAuthoringResult Result = FFluxPrimeAuthoringService::CreateDraft(Request);
		ON_SCOPE_EXIT
		{
			if (!Result.CreatedAssets.IsEmpty())
			{
				ObjectTools::DeleteObjectsUnchecked(Result.CreatedAssets);
			}
		};

		TestTrue(*FString::Printf(TEXT("Multi-LOD CreateDraft succeeded (%s)"), *Result.Error), Result.bSucceeded);
		// 2 (State+Identity) + 5 (Base VAT bundle) + 2 (LOD1 TX+MI) + 1 (LOD2 NoWPO MI) = 10 created assets
		TestEqual(TEXT("Created 10 assets (State, Identity, VAT, 2 shared TX, LOD0 TX+MI, LOD1 TX+MI, LOD2 NoWPO MI)"),
			Result.CreatedAssets.Num(), 10);

		UFluxPrimeBaseEntityConfiguration* Identity = nullptr;
		UFluxPrimeAnimationData* VAT = nullptr;
		for (UObject* Obj : Result.CreatedAssets)
		{
			if (auto* Id = Cast<UFluxPrimeBaseEntityConfiguration>(Obj)) Identity = Id;
			else if (auto* Anim = Cast<UFluxPrimeAnimationData>(Obj)) VAT = Anim;
		}

		if (TestNotNull(TEXT("Identity created"), Identity) && TestNotNull(TEXT("VAT created"), VAT))
		{
			TestEqual(TEXT("DA_*_VAT->StaticMesh synced to supplied mesh"), VAT->StaticMesh.Get(), MultiLODMesh);
			TestEqual(TEXT("DA_*_Identity->Mesh synced to supplied mesh"), Identity->Mesh.Get(), MultiLODMesh);
			TestEqual(TEXT("DA_*_VAT->UVChannel is 1"), VAT->UVChannel, 1);
			TestEqual(TEXT("DA_*_VAT->LODSettings populated with 3 entries"), VAT->LODSettings.Num(), 3);
			TestTrue(TEXT("DA_*_VAT->bLastLODDisableWPO preserved"), VAT->bLastLODDisableWPO);
			TestNotNull(TEXT("LOD1 BoneWeight provisioned"), VAT->LODSettings[1].BoneWeightTexture.LoadSynchronous());
			TestNotNull(TEXT("LOD1 MI provisioned"), VAT->LODSettings[1].MaterialInstance.LoadSynchronous());
			TestTrue(TEXT("LOD2 NoWPO has no BoneWeight"), VAT->LODSettings[2].BoneWeightTexture.IsNull());
			TestNotNull(TEXT("LOD2 NoWPO MI provisioned"), VAT->LODSettings[2].MaterialInstance.LoadSynchronous());

			TestEqual(TEXT("MultiLODMesh has 3 material slots wired"), MultiLODMesh->GetStaticMaterials().Num(), 3);
			for (int32 LODIdx = 0; LODIdx < 3; ++LODIdx)
			{
				TestEqual(*FString::Printf(TEXT("MultiLODMesh LOD %d section 0 points to slot %d"), LODIdx, LODIdx),
					MultiLODMesh->GetSectionInfoMap().Get(LODIdx, 0).MaterialIndex, LODIdx);
			}
		}
	}

	// 2. Pre-check collision on VAT/LOD1/MI_* rejects entire draft with 0 created assets
	{
		const FString Name = TEXT("MultiCol_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString OccupiedLOD1 = Folder / TEXT("VAT/LOD1") / FString::Printf(TEXT("MI_%s_VAT_LOD1"), *Name);
		UPackage* Occupied = NewObject<UPackage>(nullptr, *OccupiedLOD1, RF_Transient);
		UFluxPrimeAnimationData* Placeholder = NewObject<UFluxPrimeAnimationData>(Occupied);
		ON_SCOPE_EXIT
		{
			if (Occupied)
			{
				Occupied->MarkAsGarbage();
			}
		};

		FFluxPrimeDraftRequest Request;
		Request.PackagePath = Folder;
		Request.Name = Name;
		Request.bCreateVAT = true;
		Request.bUseVATSubfolder = true;
		Request.VATBaseMaterialOverride = EngineBase;
		Request.StaticMesh = MultiLODMesh;

		const FFluxPrimeAuthoringResult Result = FFluxPrimeAuthoringService::CreateDraft(Request);
		TestFalse(TEXT("Collision on VAT/LOD1 MI rejects whole draft"), Result.bSucceeded);
		TestTrue(TEXT("Zero assets created on LOD1 collision"), Result.CreatedAssets.IsEmpty());
		TestTrue(TEXT("Occupied placeholder remains valid"), IsValid(Placeholder));
	}

	// 3. Missing StaticLODBaseMaterial when bLastLODDisableWPO = true on multi-LOD rejects before creating any asset
	{
		UFluxPrimeEditorSettings* Settings = GetMutableDefault<UFluxPrimeEditorSettings>();
		const TSoftObjectPtr<UMaterialInterface> SavedStaticLOD = Settings ? Settings->DefaultStaticLODBaseMaterial : TSoftObjectPtr<UMaterialInterface>();
		if (Settings)
		{
			Settings->DefaultStaticLODBaseMaterial.Reset();
		}
		ON_SCOPE_EXIT
		{
			if (Settings)
			{
				Settings->DefaultStaticLODBaseMaterial = SavedStaticLOD;
			}
		};

		FFluxPrimeDraftRequest Request;
		Request.PackagePath = Folder;
		Request.Name = TEXT("NoWPOFail_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Request.bCreateVAT = true;
		Request.VATBaseMaterialOverride = EngineBase;
		Request.StaticMesh = MultiLODMesh;
		Request.bLastLODDisableWPO = true;

		const FFluxPrimeAuthoringResult Result = FFluxPrimeAuthoringService::CreateDraft(Request);
		TestFalse(TEXT("Missing StaticLODBaseMaterial rejected up front"), Result.bSucceeded);
		TestTrue(TEXT("Zero assets created when StaticLODBaseMaterial missing"), Result.CreatedAssets.IsEmpty());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeContentBrowserMenusTest,
	"FluxPrime.Editor.Authoring.ContentBrowserMenusAndFactories",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeContentBrowserMenusTest::RunTest(const FString& Parameters)
{
	// 1. Verify AddNew workflow factories share the fluxPrime category and Workflows submenu cleanly.
	UFluxPrimeCreateEntityDraftFactory* DraftFactory = NewObject<UFluxPrimeCreateEntityDraftFactory>(GetTransientPackage());
	UFluxPrimeCreateVATBundleFactory* VATBundleFactory = NewObject<UFluxPrimeCreateVATBundleFactory>(GetTransientPackage());
	if (!TestNotNull(TEXT("Draft workflow factory instantiated"), DraftFactory) ||
		!TestNotNull(TEXT("VAT bundle workflow factory instantiated"), VATBundleFactory))
	{
		return false;
	}

	TestTrue(TEXT("Draft factory appears in New Asset menu"), DraftFactory->ShouldShowInNewMenu());
	TestTrue(TEXT("VAT bundle factory appears in New Asset menu"), VATBundleFactory->ShouldShowInNewMenu());
	TestEqual(TEXT("Draft factory shares fluxPrime menu category"),
		DraftFactory->GetMenuCategories(), UFluxPrimeAssetFactory::Category);
	TestEqual(TEXT("VAT bundle factory shares fluxPrime menu category"),
		VATBundleFactory->GetMenuCategories(), UFluxPrimeAssetFactory::Category);
	TestEqual(TEXT("Draft factory display name"),
		DraftFactory->GetDisplayName().ToString(), FString(TEXT("Create Entity Draft")));
	TestEqual(TEXT("VAT bundle factory display name"),
		VATBundleFactory->GetDisplayName().ToString(), FString(TEXT("Create VAT Bundle")));
	TestFalse(TEXT("Draft factory tooltip is non-empty"), DraftFactory->GetToolTip().IsEmpty());
	TestFalse(TEXT("VAT bundle factory tooltip is non-empty"), VATBundleFactory->GetToolTip().IsEmpty());

	const TArray<FText>& DraftSubmenus = DraftFactory->GetMenuCategorySubMenus();
	const TArray<FText>& VATSubmenus = VATBundleFactory->GetMenuCategorySubMenus();
	if (TestEqual(TEXT("Draft factory has 1 submenu level"), DraftSubmenus.Num(), 1))
	{
		TestEqual(TEXT("Draft factory submenu is Workflows"), DraftSubmenus[0].ToString(), FString(TEXT("Workflows")));
	}
	if (TestEqual(TEXT("VAT bundle factory has 1 submenu level"), VATSubmenus.Num(), 1))
	{
		TestEqual(TEXT("VAT bundle factory submenu is Workflows"), VATSubmenus[0].ToString(), FString(TEXT("Workflows")));
	}

	TestFalse(TEXT("Draft factory ConfigureProperties returns false cleanly in headless mode"),
		DraftFactory->ConfigureProperties());
	TestFalse(TEXT("VAT bundle factory ConfigureProperties returns false cleanly in headless mode"),
		VATBundleFactory->ConfigureProperties());
	TestNull(TEXT("Draft factory FactoryCreateNew returns null"),
		DraftFactory->FactoryCreateNew(UFluxPrimeEntityConfiguration::StaticClass(), GetTransientPackage(), NAME_None, RF_NoFlags, nullptr, GWarn));
	TestNull(TEXT("VAT bundle factory FactoryCreateNew returns null"),
		VATBundleFactory->FactoryCreateNew(UFluxPrimeAnimationData::StaticClass(), GetTransientPackage(), NAME_None, RF_NoFlags, nullptr, GWarn));

	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	const TArray<UFactory*> NewAssetFactories = AssetTools.GetNewAssetFactories();
	TestTrue(TEXT("AssetTools exposes UFluxPrimeCreateEntityDraftFactory"),
		NewAssetFactories.ContainsByPredicate([](const UFactory* Factory)
		{
			return Factory && Factory->GetClass() == UFluxPrimeCreateEntityDraftFactory::StaticClass();
		}));
	TestTrue(TEXT("AssetTools exposes UFluxPrimeCreateVATBundleFactory"),
		NewAssetFactories.ContainsByPredicate([](const UFactory* Factory)
		{
			return Factory && Factory->GetClass() == UFluxPrimeCreateVATBundleFactory::StaticClass();
		}));

	// 2. Verify ContentBrowser.AddNewContextMenu has no dangling FluxPrime root section and
	//    ContentBrowser.AssetContextMenu places a single "fluxPrime" submenu right after GetAssetActions.
	UToolMenus* ToolMenus = UToolMenus::Get();
	if (!TestNotNull(TEXT("UToolMenus singleton available"), ToolMenus))
	{
		return false;
	}

	const FName AssetMenuName(TEXT("ContentBrowser.AssetContextMenu"));
	const bool bAssetMenuWasRegistered = ToolMenus->IsMenuRegistered(AssetMenuName);
	if (!bAssetMenuWasRegistered)
	{
		UToolMenu* BaseAssetMenu = ToolMenus->RegisterMenu(AssetMenuName);
		BaseAssetMenu->FindOrAddSection(TEXT("GetAssetActions"));
		BaseAssetMenu->FindOrAddSection(TEXT("CommonAssetActions"));
		BaseAssetMenu->FindOrAddSection(TEXT("AssetContextReferences"));
	}

	FluxPrimeAuthoringMenus::Register();
	ON_SCOPE_EXIT
	{
		FluxPrimeAuthoringMenus::Unregister();
	};

	if (const UToolMenu* AddNewMenu = ToolMenus->FindMenu(TEXT("ContentBrowser.AddNewContextMenu")))
	{
		TestFalse(TEXT("AddNewContextMenu has no top-level FluxPrime section"),
			AddNewMenu->ContainsSection(TEXT("FluxPrime")));
	}

	auto GenerateAssetMenu = [ToolMenus, AssetMenuName](const TArray<FAssetData>& SelectedAssets) -> UToolMenu*
	{
		UContentBrowserAssetContextMenuContext* CBContext = NewObject<UContentBrowserAssetContextMenuContext>();
		CBContext->SelectedAssets = SelectedAssets;
		FToolMenuContext MenuContext(CBContext);
		if (UClass* FileMenuContextClass = FindObject<UClass>(
			nullptr,
			TEXT("/Script/ContentBrowserData.ContentBrowserDataMenuContext_FileMenu")))
		{
			MenuContext.AddObject(NewObject<UObject>(GetTransientPackage(), FileMenuContextClass));
		}
		return ToolMenus->GenerateMenu(AssetMenuName, MenuContext);
	};

	// Unloaded synthetic FAssetData (non-existent package path -> verifies zero eager asset loading on right-click).
	const FAssetData UnloadedVATAsset(
		FName(TEXT("/Game/FluxPrimeAutomation/DoesNotExist_MenuTest_VAT")),
		FName(TEXT("/Game/FluxPrimeAutomation")),
		FName(TEXT("DoesNotExist_MenuTest_VAT")),
		UFluxPrimeAnimationData::StaticClass()->GetClassPathName());

	// 2a. Single UFluxPrimeAnimationData -> FluxPrime section right after GetAssetActions, containing fluxPrime submenu with Bake VAT & Build & Bake VAT LODs.
	{
		UToolMenu* Generated = GenerateAssetMenu({ UnloadedVATAsset });
		if (TestNotNull(TEXT("Generated AssetContextMenu for single VAT asset"), Generated))
		{
			TestFalse(TEXT("Unloaded VAT asset was not eagerly loaded on right-click"), UnloadedVATAsset.IsAssetLoaded());

			int32 GetAssetActionsIdx = INDEX_NONE;
			int32 FluxPrimeIdx = INDEX_NONE;
			int32 CommonIdx = INDEX_NONE;
			int32 ReferencesIdx = INDEX_NONE;
			for (int32 Idx = 0; Idx < Generated->Sections.Num(); ++Idx)
			{
				const FName SectionName = Generated->Sections[Idx].Name;
				if (SectionName == TEXT("GetAssetActions")) GetAssetActionsIdx = Idx;
				else if (SectionName == TEXT("FluxPrime")) FluxPrimeIdx = Idx;
				else if (SectionName == TEXT("CommonAssetActions")) CommonIdx = Idx;
				else if (SectionName == TEXT("AssetContextReferences")) ReferencesIdx = Idx;
			}

			TestTrue(TEXT("GetAssetActions section exists"), GetAssetActionsIdx != INDEX_NONE);
			TestTrue(TEXT("FluxPrime section exists"), FluxPrimeIdx != INDEX_NONE);
			TestEqual(TEXT("FluxPrime section is positioned immediately after GetAssetActions"),
				FluxPrimeIdx, GetAssetActionsIdx + 1);
			if (CommonIdx != INDEX_NONE)
			{
				TestTrue(TEXT("FluxPrime section appears before CommonAssetActions"), FluxPrimeIdx < CommonIdx);
			}
			if (ReferencesIdx != INDEX_NONE)
			{
				TestTrue(TEXT("FluxPrime section appears before AssetContextReferences"), FluxPrimeIdx < ReferencesIdx);
			}

			if (const FToolMenuSection* FluxSection = Generated->FindSection(TEXT("FluxPrime")))
			{
				TestEqual(TEXT("FluxPrime section contains exactly 1 submenu entry (no raw top-level entries)"),
					FluxSection->Blocks.Num(), 1);
				const FToolMenuEntry* SubMenuEntry = FluxSection->FindEntry(TEXT("FluxPrimeSubMenu"));
				if (TestNotNull(TEXT("FluxPrimeSubMenu entry present"), SubMenuEntry))
				{
					TestTrue(TEXT("Entry is a submenu"), SubMenuEntry->IsSubMenu());
					TestEqual(TEXT("Submenu label is fluxPrime"),
						SubMenuEntry->Label.Get().ToString(), FString(TEXT("fluxPrime")));
					TestTrue(TEXT("Submenu delegate is bound"),
						SubMenuEntry->SubMenuData.ConstructMenu.NewToolMenu.IsBound());

					if (SubMenuEntry->SubMenuData.ConstructMenu.NewToolMenu.IsBound())
					{
						UToolMenu* SubMenu = NewObject<UToolMenu>(GetTransientPackage());
						SubMenu->Context = Generated->Context;
						SubMenuEntry->SubMenuData.ConstructMenu.NewToolMenu.Execute(SubMenu);
						if (const FToolMenuSection* ActionsSection = SubMenu->FindSection(TEXT("FluxPrimeActions")))
						{
							TestEqual(TEXT("VAT submenu contains 2 entries"), ActionsSection->Blocks.Num(), 2);
							const FToolMenuEntry* BakeEntry = ActionsSection->FindEntry(TEXT("FluxPrimeBakeVAT"));
							const FToolMenuEntry* BakeLODsEntry = ActionsSection->FindEntry(TEXT("FluxPrimeBuildAndBakeVATLODs"));
							if (TestNotNull(TEXT("Bake VAT entry present"), BakeEntry))
							{
								TestEqual(TEXT("Bake VAT label"), BakeEntry->Label.Get().ToString(), FString(TEXT("Bake VAT")));
							}
							if (TestNotNull(TEXT("Build & Bake VAT LODs entry present"), BakeLODsEntry))
							{
								TestEqual(TEXT("Build & Bake VAT LODs label"),
									BakeLODsEntry->Label.Get().ToString(), FString(TEXT("Build & Bake VAT LODs")));
							}
						}
					}
				}
			}
		}
	}

	// 2b. Multi-selection of 2 VAT assets -> FluxPrime section stays empty (preserves single-selection predicate).
	{
		UToolMenu* Generated = GenerateAssetMenu({ UnloadedVATAsset, UnloadedVATAsset });
		if (TestNotNull(TEXT("Generated AssetContextMenu for multi-selection"), Generated))
		{
			const FToolMenuSection* FluxSection = Generated->FindSection(TEXT("FluxPrime"));
			TestTrue(TEXT("Multi-selection emits 0 entries in FluxPrime section"),
				!FluxSection || FluxSection->Blocks.IsEmpty());
		}
	}

	// 2c. Unrelated asset (UStaticMesh) -> FluxPrime section stays empty.
	{
		const FAssetData StaticMeshAsset(
			FName(TEXT("/Engine/BasicShapes/Cube")),
			FName(TEXT("/Engine/BasicShapes")),
			FName(TEXT("Cube")),
			UStaticMesh::StaticClass()->GetClassPathName());
		UToolMenu* Generated = GenerateAssetMenu({ StaticMeshAsset });
		if (TestNotNull(TEXT("Generated AssetContextMenu for StaticMesh"), Generated))
		{
			const FToolMenuSection* FluxSection = Generated->FindSection(TEXT("FluxPrime"));
			TestTrue(TEXT("Unrelated asset emits 0 entries in FluxPrime section"),
				!FluxSection || FluxSection->Blocks.IsEmpty());
		}
	}

	return true;
}
#endif
