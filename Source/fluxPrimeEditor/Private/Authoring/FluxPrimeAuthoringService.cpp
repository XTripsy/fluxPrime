#include "Authoring/FluxPrimeAuthoringService.h"

#include "Editor.h"
#include "Misc/PackageName.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Factories/DataAssetFactory.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "ScopedTransaction.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"

FFluxPrimeAuthoringResult FFluxPrimeAuthoringService::CreateDraft(const FFluxPrimeDraftRequest& Request)
{
	FFluxPrimeAuthoringResult Result;
	if (!Request.PackagePath.StartsWith(TEXT("/Game/")) ||
		!FPackageName::IsValidLongPackageName(Request.PackagePath))
	{
		Result.Error = TEXT("Choose a writable folder beneath /Game for the draft assets.");
		return Result;
	}
	if ((GEditor && GEditor->PlayWorld) || Request.Name.IsEmpty() ||
		!Request.Name.ToLower().Equals(FPaths::MakeValidFileName(Request.Name).ToLower()) ||
		Request.Name.Contains(TEXT("/")) || Request.Name.Contains(TEXT(".")))
	{
		Result.Error = TEXT("Stop PIE and use a nonempty asset name without path separators or punctuation.");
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
	TArray<FString> Names = {TEXT("DA_") + Request.Name + TEXT("_State"), TEXT("DA_") + Request.Name + TEXT("_Identity")};
	if (Request.bCreateVAT) Names.Add(TEXT("DA_") + Request.Name + TEXT("_VAT"));
	for (const FString& Name : Names)
	{
		const FString Package = Request.PackagePath / Name;
		if (!FPackageName::IsValidLongPackageName(Package) || FindPackage(nullptr, *Package) ||
			FPackageName::DoesPackageExist(Package))
		{
			Result.Error = TEXT("Invalid or occupied destination: ") + Package;
			return Result;
		}
		FString Directory = FPaths::GetPath(FPackageName::LongPackageNameToFilename(Package));
		while (!IFileManager::Get().DirectoryExists(*Directory) && !Directory.IsEmpty())
		{
			const FString Parent = FPaths::GetPath(Directory);
			if (Parent == Directory) break;
			Directory = Parent;
		}
		if (Directory.IsEmpty() || IFileManager::Get().IsReadOnly(*Directory))
		{
			Result.Error = TEXT("Destination is not writable: ") + Package;
			return Result;
		}
	}
	IAssetTools& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	auto Create = [&](int32 Index, UClass* Class, UObject* Source) -> UObject*
	{
		UObject* Asset;
		if (Source) Asset = Tools.DuplicateAsset(Names[Index], Request.PackagePath, Source);
		else
		{
			UDataAssetFactory* Factory = NewObject<UDataAssetFactory>();
			Factory->DataAssetClass = Class;
			Asset = Tools.CreateAsset(Names[Index], Request.PackagePath, Class, Factory);
		}
		if (Asset) Result.CreatedAssets.Add(Asset);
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

	UFluxPrimeStateConfiguration* State = Cast<UFluxPrimeStateConfiguration>(Create(0, UFluxPrimeStateConfiguration::StaticClass(), Template));
	UFluxPrimeBaseEntityConfiguration* Identity = State ? Cast<UFluxPrimeBaseEntityConfiguration>(Create(1, IdentityClass, IdentityTemplate)) : nullptr;
	if (Identity && Request.bCreateVAT) Animation = Cast<UFluxPrimeAnimationData>(Create(2, UFluxPrimeAnimationData::StaticClass(), nullptr));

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
		if (Result.Error.IsEmpty())
		{
			Result.Error = TEXT("Draft creation failed. Operation-owned partial assets were scheduled for cleanup.");
		}
		TArray<TWeakObjectPtr<UObject>> Partial;
		for (UObject* Asset : Result.CreatedAssets) Partial.Add(Asset);
		ObjectTools::DeleteObjectsUnchecked(Result.CreatedAssets);
		for (const auto& Asset : Partial)
		{
			if (Asset.IsValid() && Asset->IsAsset()) Result.RemainingPaths.Add(Asset->GetPathName());
		}
		if (!Result.RemainingPaths.IsEmpty()) Result.Error += TEXT(" Delete the reported remaining assets manually before retrying.");
		Result.CreatedAssets.Reset();
		return Result;
	}
	Identity->Modify();
	Identity->Identity = FName(*Request.Name);
	Identity->StateIdentity = State;
	for (UObject* Asset : Result.CreatedAssets) Asset->MarkPackageDirty();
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
