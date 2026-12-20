#include "Authoring/FluxPrimeAuthoringService.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Editor.h"
#include "Engine/Texture2D.h"
#include "Factories/DataAssetFactory.h"
#include "Factories/MaterialInstanceConstantFactoryNew.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "ScopedTransaction.h"
#include "Settings/FluxPrimeEditorSettings.h"

namespace FluxPrimeAuthoringPrivate
{
	struct FVATBundleTargets
	{
		FString DataAssetFolder;
		FString SharedOutputFolder;
		FString LOD0OutputFolder;
		FString DataAssetName;
		FString BonePositionName;
		FString BoneRotationName;
		FString BoneWeightName;
		FString MaterialInstanceName;

		void AppendPackages(TArray<FString>& OutPackages) const
		{
			OutPackages.Add(DataAssetFolder / DataAssetName);
			OutPackages.Add(SharedOutputFolder / BonePositionName);
			OutPackages.Add(SharedOutputFolder / BoneRotationName);
			OutPackages.Add(LOD0OutputFolder / BoneWeightName);
			OutPackages.Add(LOD0OutputFolder / MaterialInstanceName);
		}
	};

	static FVATBundleTargets BuildVATBundleTargets(const FString& PackagePath, const FString& Name, const bool bUseVATSubfolder)
	{
		FVATBundleTargets Targets;
		Targets.DataAssetFolder = PackagePath;
		Targets.SharedOutputFolder = bUseVATSubfolder ? (PackagePath / TEXT("VAT")) : PackagePath;
		Targets.LOD0OutputFolder = bUseVATSubfolder ? (Targets.SharedOutputFolder / TEXT("LOD0")) : PackagePath;
		Targets.DataAssetName = TEXT("DA_") + Name + TEXT("_VAT");
		Targets.BonePositionName = TEXT("TX_") + Name + TEXT("_BonePosition");
		Targets.BoneRotationName = TEXT("TX_") + Name + TEXT("_BoneRotation");
		Targets.BoneWeightName = TEXT("TX_") + Name + TEXT("_BoneWeight_LOD0");
		Targets.MaterialInstanceName = TEXT("MI_") + Name + TEXT("_VAT_LOD0");
		return Targets;
	}

	static bool ValidateFolderAndName(const FString& PackagePath, const FString& Name, const TCHAR* FolderError, FString& OutError)
	{
		if (!PackagePath.StartsWith(TEXT("/Game/")) ||
			!FPackageName::IsValidLongPackageName(PackagePath))
		{
			OutError = FolderError;
			return false;
		}
		if ((GEditor && GEditor->PlayWorld) || Name.IsEmpty() ||
			!Name.ToLower().Equals(FPaths::MakeValidFileName(Name).ToLower()) ||
			Name.Contains(TEXT("/")) || Name.Contains(TEXT(".")))
		{
			OutError = TEXT("Stop PIE and use a nonempty asset name without path separators or punctuation.");
			return false;
		}
		return true;
	}

	static bool ResolveVATBaseMaterial(
		const TSoftObjectPtr<UMaterialInterface>& OverrideMaterial,
		const FString& MaterialInstanceName,
		UMaterialInterface*& OutBaseMaterial,
		FFluxPrimeAuthoringResult& Result)
	{
		OutBaseMaterial = nullptr;
		if (!OverrideMaterial.IsNull())
		{
			OutBaseMaterial = OverrideMaterial.LoadSynchronous();
			if (!OutBaseMaterial)
			{
				Result.Error = FString::Printf(
					TEXT("The VAT base material override '%s' could not be loaded."),
					*OverrideMaterial.ToString());
				return false;
			}
			return true;
		}

		const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>();
		const TSoftObjectPtr<UMaterialInterface> DefaultMaterial = Settings
			? Settings->DefaultVATBaseMaterial
			: TSoftObjectPtr<UMaterialInterface>();

		if (!DefaultMaterial.IsNull())
		{
			OutBaseMaterial = DefaultMaterial.LoadSynchronous();
		}

		if (!OutBaseMaterial)
		{
			const FString DefaultPath = DefaultMaterial.IsNull()
				? TEXT("<unset>")
				: DefaultMaterial.ToString();
			Result.Warnings.Add(FString::Printf(
				TEXT("Default VAT base material '%s' was not found; %s was created unparented. Assign a parent material before baking."),
				*DefaultPath,
				*MaterialInstanceName));
		}
		return true;
	}

	static UFluxPrimeAnimationData* CreateVATBundleAssets(
		IAssetTools& Tools,
		const FVATBundleTargets& Targets,
		UMaterialInterface* BaseMaterial,
		TArray<UObject*>& CreatedAssets)
	{
		UDataAssetFactory* DataAssetFactory = NewObject<UDataAssetFactory>();
		DataAssetFactory->DataAssetClass = UFluxPrimeAnimationData::StaticClass();
		UFluxPrimeAnimationData* AnimationData = Cast<UFluxPrimeAnimationData>(
			Tools.CreateAsset(Targets.DataAssetName, Targets.DataAssetFolder, UFluxPrimeAnimationData::StaticClass(), DataAssetFactory));
		if (!AnimationData)
		{
			return nullptr;
		}
		CreatedAssets.Add(AnimationData);

		UTexture2D* BonePositionTexture = FFluxPrimeAuthoringService::CreatePlaceholderVATTexture(
			Targets.SharedOutputFolder, Targets.BonePositionName, CreatedAssets);
		UTexture2D* BoneRotationTexture = BonePositionTexture
			? FFluxPrimeAuthoringService::CreatePlaceholderVATTexture(Targets.SharedOutputFolder, Targets.BoneRotationName, CreatedAssets)
			: nullptr;
		UTexture2D* BoneWeightTexture = BoneRotationTexture
			? FFluxPrimeAuthoringService::CreatePlaceholderVATTexture(Targets.LOD0OutputFolder, Targets.BoneWeightName, CreatedAssets)
			: nullptr;
		UMaterialInstanceConstant* MaterialInstance = BoneWeightTexture
			? FFluxPrimeAuthoringService::CreateVATMaterialInstance(Targets.LOD0OutputFolder, Targets.MaterialInstanceName, BaseMaterial, CreatedAssets)
			: nullptr;

		if (!BonePositionTexture || !BoneRotationTexture || !BoneWeightTexture || !MaterialInstance)
		{
			return nullptr;
		}

		AnimationData->Modify();
		AnimationData->Mode = EAnimToTextureMode::Bone;
		AnimationData->BonePositionTexture = BonePositionTexture;
		AnimationData->BoneRotationTexture = BoneRotationTexture;
		AnimationData->BoneWeightTexture = BoneWeightTexture;
		AnimationData->TargetMaterialInstances.Reset();
		AnimationData->TargetMaterialInstances.Add(MaterialInstance);
		return AnimationData;
	}

	// Rollback delegated to FFluxPrimeAuthoringService::RollbackCreatedAssets.
}

bool FFluxPrimeAuthoringService::ValidateDestinationPackages(TConstArrayView<FString> Packages, FString& OutError)
{
	for (const FString& Package : Packages)
	{
		if (!FPackageName::IsValidLongPackageName(Package) || FindPackage(nullptr, *Package) ||
			FPackageName::DoesPackageExist(Package))
		{
			OutError = TEXT("Invalid or occupied destination: ") + Package;
			return false;
		}
		FString Directory = FPaths::GetPath(FPackageName::LongPackageNameToFilename(Package));
		while (!IFileManager::Get().DirectoryExists(*Directory) && !Directory.IsEmpty())
		{
			const FString Parent = FPaths::GetPath(Directory);
			if (Parent == Directory)
			{
				break;
			}
			Directory = Parent;
		}
		if (Directory.IsEmpty() || IFileManager::Get().IsReadOnly(*Directory))
		{
			OutError = TEXT("Destination is not writable: ") + Package;
			return false;
		}
	}
	return true;
}

UTexture2D* FFluxPrimeAuthoringService::CreatePlaceholderVATTexture(
	const FString& FolderPath,
	const FString& AssetName,
	TArray<UObject*>& CreatedAssets)
{
	const FString PackageName = FolderPath / AssetName;
	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		return nullptr;
	}

	UTexture2D* Texture = NewObject<UTexture2D>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!Texture)
	{
		return nullptr;
	}

	const uint8 ZeroPixel[8] = {};
	Texture->Source.Init(1, 1, 1, 1, ETextureSourceFormat::TSF_RGBA16F, ZeroPixel);
	Texture->SRGB = false;
	Texture->MipGenSettings = TMGS_NoMipmaps;
	Texture->Filter = TF_Nearest;
	Texture->CompressionSettings = TC_HDR;
	Texture->PostEditChange();

	FAssetRegistryModule::AssetCreated(Texture);
	Texture->MarkPackageDirty();
	CreatedAssets.Add(Texture);
	return Texture;
}

UMaterialInstanceConstant* FFluxPrimeAuthoringService::CreateVATMaterialInstance(
	const FString& FolderPath,
	const FString& AssetName,
	UMaterialInterface* BaseMaterial,
	TArray<UObject*>& CreatedAssets)
{
	IAssetTools& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	UMaterialInstanceConstantFactoryNew* Factory = NewObject<UMaterialInstanceConstantFactoryNew>();
	Factory->InitialParent = BaseMaterial;
	UMaterialInstanceConstant* MaterialInstance = Cast<UMaterialInstanceConstant>(
		Tools.CreateAsset(AssetName, FolderPath, UMaterialInstanceConstant::StaticClass(), Factory));
	if (MaterialInstance)
	{
		CreatedAssets.Add(MaterialInstance);
	}
	return MaterialInstance;
}

void FFluxPrimeAuthoringService::RollbackCreatedAssets(
	TArray<UObject*>& CreatedAssets,
	TArray<FString>& OutRemainingPaths,
	FString& InOutError,
	const TCHAR* DefaultError)
{
	if (InOutError.IsEmpty())
	{
		InOutError = DefaultError;
	}
	TArray<TWeakObjectPtr<UObject>> Partial;
	for (UObject* Asset : CreatedAssets)
	{
		Partial.Add(Asset);
	}
	ObjectTools::DeleteObjectsUnchecked(CreatedAssets);
	for (const TWeakObjectPtr<UObject>& Asset : Partial)
	{
		if (Asset.IsValid() && Asset->IsAsset())
		{
			OutRemainingPaths.Add(Asset->GetPathName());
		}
	}
	if (!OutRemainingPaths.IsEmpty())
	{
		InOutError += TEXT(" Delete the reported remaining assets manually before retrying.");
	}
	CreatedAssets.Reset();
}

FFluxPrimeAuthoringResult FFluxPrimeAuthoringService::CreateDraft(const FFluxPrimeDraftRequest& Request)
{
	FFluxPrimeAuthoringResult Result;
	if (!FluxPrimeAuthoringPrivate::ValidateFolderAndName(
		Request.PackagePath,
		Request.Name,
		TEXT("Choose a writable folder beneath /Game for the draft assets."),
		Result.Error))
	{
		return Result;
	}
	UFluxPrimeBaseEntityConfiguration* IdentityTemplate = Request.IdentityTemplate.LoadSynchronous();
	if (!Request.IdentityTemplate.IsNull() && !IdentityTemplate)
	{
		Result.Error = TEXT("The Identity template could not be loaded.");
		return Result;
	}
	UFluxPrimeStateConfiguration* Template = Request.StateTemplate.LoadSynchronous();
	UFluxPrimeAnimationData* Animation = Request.Animation.LoadSynchronous();
	if ((!Request.StateTemplate.IsNull() && !Template) || (!Request.Animation.IsNull() && !Animation) ||
		(Request.bCreateVAT && !Request.Animation.IsNull()))
	{
		Result.Error = TEXT("Resolve the selected templates and choose either an existing VAT or a new VAT.");
		return Result;
	}

	const FString StateAssetName = TEXT("DA_") + Request.Name + TEXT("_State");
	const FString IdentityAssetName = TEXT("DA_") + Request.Name + TEXT("_Identity");
	TArray<FString> DestinationPackages = {
		Request.PackagePath / StateAssetName,
		Request.PackagePath / IdentityAssetName
	};

	FluxPrimeAuthoringPrivate::FVATBundleTargets VATTargets;
	if (Request.bCreateVAT)
	{
		VATTargets = FluxPrimeAuthoringPrivate::BuildVATBundleTargets(Request.PackagePath, Request.Name, Request.bUseVATSubfolder);
		VATTargets.AppendPackages(DestinationPackages);
	}

	if (!FFluxPrimeAuthoringService::ValidateDestinationPackages(DestinationPackages, Result.Error))
	{
		return Result;
	}

	UMaterialInterface* VATBaseMaterial = nullptr;
	if (Request.bCreateVAT)
	{
		if (!FluxPrimeAuthoringPrivate::ResolveVATBaseMaterial(
			Request.VATBaseMaterialOverride,
			VATTargets.MaterialInstanceName,
			VATBaseMaterial,
			Result))
		{
			return Result;
		}
	}

	IAssetTools& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	auto CreateDataAsset = [&](const FString& AssetName, UClass* Class, UObject* Source) -> UObject*
	{
		UObject* Asset;
		if (Source)
		{
			Asset = Tools.DuplicateAsset(AssetName, Request.PackagePath, Source);
		}
		else
		{
			UDataAssetFactory* Factory = NewObject<UDataAssetFactory>();
			Factory->DataAssetClass = Class;
			Asset = Tools.CreateAsset(AssetName, Request.PackagePath, Class, Factory);
		}
		if (Asset)
		{
			Result.CreatedAssets.Add(Asset);
		}
		return Asset;
	};

	UClass* IdentityClass = nullptr;
	if (IdentityTemplate)
	{
		IdentityClass = IdentityTemplate->GetClass();
	}
	else if (const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>())
	{
		UFluxPrimeBaseEntityConfiguration* SettingsTemplate = Settings->IdentityTemplate.LoadSynchronous();
		const FName Domain = SettingsTemplate ? SettingsTemplate->GetDomainName() : NAME_None;
		if (!Domain.IsNone())
		{
			if (const FFluxPrimeDomainDescriptor* Descriptor =
				FFluxPrimeStateMachineRegistry::Get().FindDomain(Domain))
			{
				if (Descriptor->GetDefaultIdentityClass)
				{
					IdentityClass = Descriptor->GetDefaultIdentityClass();
				}
			}
		}
	}
	if (!IdentityClass)
	{
		IdentityClass = UFluxPrimeEntityConfiguration::StaticClass();
	}

	UFluxPrimeStateConfiguration* State = Cast<UFluxPrimeStateConfiguration>(
		CreateDataAsset(StateAssetName, UFluxPrimeStateConfiguration::StaticClass(), Template));
	UFluxPrimeBaseEntityConfiguration* Identity = State
		? Cast<UFluxPrimeBaseEntityConfiguration>(CreateDataAsset(IdentityAssetName, IdentityClass, IdentityTemplate))
		: nullptr;
	if (Identity && Request.bCreateVAT)
	{
		Animation = FluxPrimeAuthoringPrivate::CreateVATBundleAssets(Tools, VATTargets, VATBaseMaterial, Result.CreatedAssets);
	}

	bool bReferenceFailed = false;
	if (Identity && Animation)
	{
		TArray<FFluxPrimeConfigReference> References;
		Identity->GetConfigurationReferences(References);
		const bool bHasAnimationSlot = References.ContainsByPredicate(
			[](const FFluxPrimeConfigReference& Reference)
			{
				return Reference.Slot == FName(TEXT("Animation"));
			});
		if (bHasAnimationSlot)
		{
			FString ReferenceError;
			if (!Identity->SetConfigurationReference(FName(TEXT("Animation")), Animation, ReferenceError))
			{
				Result.Error = ReferenceError;
				bReferenceFailed = true;
			}
		}
	}

	if (!State || !Identity || bReferenceFailed || (Request.bCreateVAT && !Animation))
	{
		FFluxPrimeAuthoringService::RollbackCreatedAssets(
			Result.CreatedAssets,
			Result.RemainingPaths,
			Result.Error,
			TEXT("Draft creation failed. Operation-owned partial assets were scheduled for cleanup."));
		return Result;
	}

	Identity->Modify();
	Identity->Identity = FName(*Request.Name);
	Identity->StateIdentity = State;
	for (UObject* Asset : Result.CreatedAssets)
	{
		Asset->MarkPackageDirty();
	}
	Result.bSucceeded = true;
	return Result;
}

FFluxPrimeAuthoringResult FFluxPrimeAuthoringService::CreateVATBundle(const FFluxPrimeVATBundleRequest& Request)
{
	FFluxPrimeAuthoringResult Result;
	if (!FluxPrimeAuthoringPrivate::ValidateFolderAndName(
		Request.PackagePath,
		Request.Name,
		TEXT("Choose a writable folder beneath /Game for the VAT bundle assets."),
		Result.Error))
	{
		return Result;
	}

	const FluxPrimeAuthoringPrivate::FVATBundleTargets Targets =
		FluxPrimeAuthoringPrivate::BuildVATBundleTargets(Request.PackagePath, Request.Name, Request.bUseVATSubfolder);

	TArray<FString> DestinationPackages;
	Targets.AppendPackages(DestinationPackages);
	if (!FFluxPrimeAuthoringService::ValidateDestinationPackages(DestinationPackages, Result.Error))
	{
		return Result;
	}

	UMaterialInterface* BaseMaterial = nullptr;
	if (!FluxPrimeAuthoringPrivate::ResolveVATBaseMaterial(
		Request.BaseMaterialOverride,
		Targets.MaterialInstanceName,
		BaseMaterial,
		Result))
	{
		return Result;
	}

	IAssetTools& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	UFluxPrimeAnimationData* AnimationData =
		FluxPrimeAuthoringPrivate::CreateVATBundleAssets(Tools, Targets, BaseMaterial, Result.CreatedAssets);

	if (!AnimationData)
	{
		RollbackCreatedAssets(
			Result.CreatedAssets,
			Result.RemainingPaths,
			Result.Error,
			TEXT("VAT bundle creation failed. Operation-owned partial assets were scheduled for cleanup."));
		return Result;
	}

	for (UObject* Asset : Result.CreatedAssets)
	{
		Asset->MarkPackageDirty();
	}
	Result.bSucceeded = true;
	return Result;
}

FFluxPrimeAuthoringResult FFluxPrimeAuthoringService::Register(const FFluxPrimeResolvedProfile& Context,
	UFluxPrimeBaseEntityConfiguration* Identity, int32 PoolCapacity)
{
	FFluxPrimeAuthoringResult Result;
	int32 MaxPoolCapacity = 32767;
	if (Identity)
	{
		if (const FFluxPrimeDomainDescriptor* Descriptor =
			FFluxPrimeStateMachineRegistry::Get().FindDomain(Identity->GetDomainName()))
		{
			MaxPoolCapacity = FMath::Max(1, Descriptor->Limits.MaxPoolCapacity);
		}
	}
	if (!Context.IsComplete() || Context.HasErrors() || !Identity || PoolCapacity < 1 || PoolCapacity > MaxPoolCapacity)
	{
		Result.Error = FString::Printf(
			TEXT("Resolve a complete profile, select an entity identity, and set pool capacity between 1 and %d."),
			MaxPoolCapacity);
		return Result;
	}
	if (GEditor && GEditor->PlayWorld)
	{
		Result.Error = TEXT("Stop PIE before changing the catalog.");
		return Result;
	}
	UFluxPrimeEntityCatalogConfiguration* Catalog = Context.EntityCatalog.Get();
	const FString PackageName = Catalog->GetOutermost()->GetName();
	if (!PackageName.StartsWith(TEXT("/Game/")) ||
		IFileManager::Get().IsReadOnly(*FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension())))
	{
		Result.Error = TEXT("Choose a writable catalog in project content.");
		return Result;
	}
	UFluxPrimeEntityCatalogConfiguration* Candidate = DuplicateObject<UFluxPrimeEntityCatalogConfiguration>(Catalog, GetTransientPackage());
	FFluxPrimeArchetypeEntityCatalog Entry;
	Entry.EntityIdentity = Identity;
	Entry.TotalEntityOnPool = PoolCapacity;
	Candidate->ArchetypeEntityCatalog.Add(Entry);
	Result.Validation = FFluxPrimeValidationService::ValidateCandidateCatalog(Context, Candidate);
	if (Result.Validation.HasErrors())
	{
		Result.Error = Result.Validation.ToSummary();
		return Result;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("FluxPrime", "RegisterIdentity", "Register identity to catalog"));
	Catalog->SetFlags(RF_Transactional);
	Catalog->Modify();
	Catalog->ArchetypeEntityCatalog.Add(Entry);
	Catalog->PostEditChange();
	Catalog->MarkPackageDirty();
	Result.bSucceeded = true;
	return Result;
}
