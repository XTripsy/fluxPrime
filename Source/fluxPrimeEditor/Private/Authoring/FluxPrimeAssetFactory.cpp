#include "Authoring/FluxPrimeAssetFactory.h"
#include "Authoring/FluxPrimeAuthoringMenus.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"

uint32 UFluxPrimeAssetFactory::Category = 0;
UFluxPrimeAssetFactory::UFluxPrimeAssetFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
}
FText UFluxPrimeAssetFactory::GetDisplayName() const
{
	if (SupportedClass == UFluxPrimeModuleConfiguration::StaticClass()) return NSLOCTEXT("FluxPrime", "ModuleFactory", "Module Configuration");
	if (SupportedClass == UFluxPrimeSystemsConfiguration::StaticClass()) return NSLOCTEXT("FluxPrime", "SystemsFactory", "Systems Configuration");
	if (SupportedClass == UFluxPrimeDebugConfiguration::StaticClass()) return NSLOCTEXT("FluxPrime", "DebugFactory", "Debug Configuration");
	if (SupportedClass == UFluxPrimeDataStoreConfiguration::StaticClass()) return NSLOCTEXT("FluxPrime", "StoreFactory", "Data Store Configuration");
	if (SupportedClass == UFluxPrimeEntityCatalogConfiguration::StaticClass()) return NSLOCTEXT("FluxPrime", "CatalogFactory", "Entity Catalog Configuration");
	if (SupportedClass == UFluxPrimeEntityConfiguration::StaticClass()) return NSLOCTEXT("FluxPrime", "EntityFactory", "Entity Data");
	if (SupportedClass == UFluxPrimeStateConfiguration::StaticClass()) return NSLOCTEXT("FluxPrime", "EntityStateFactory", "Entity State Data");
	if (SupportedClass == UFluxPrimeAnimationData::StaticClass()) return NSLOCTEXT("FluxPrime", "AnimationFactory", "Animation Data");
	return Super::GetDisplayName();
}
uint32 UFluxPrimeAssetFactory::GetMenuCategories() const { return Category; }
const TArray<FText>& UFluxPrimeAssetFactory::GetMenuCategorySubMenus() const { Submenus = {FText::FromString(Submenu)}; return Submenus; }
UObject* UFluxPrimeAssetFactory::FactoryCreateNew(UClass* Class, UObject* Parent, FName Name,
	EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	if (!Class || Class != SupportedClass) return nullptr;
	UObject* Template = nullptr;
	const auto& Templates = GetDefault<UFluxPrimeEditorSettings>()->AssetTemplates;
	if (const auto* Reference = Templates.Find(TSoftClassPtr<UObject>(Class)))
	{
		Template = Reference->LoadSynchronous();
		if (!Template || !Template->IsA(Class)) return nullptr;
	}
	return NewObject<UObject>(Parent, Class, Name, Flags | RF_Transactional, Template);
}
UFluxPrimeModuleFactory::UFluxPrimeModuleFactory() { SupportedClass = UFluxPrimeModuleConfiguration::StaticClass(); Submenu = TEXT("Configurations"); }
UFluxPrimeSystemsFactory::UFluxPrimeSystemsFactory() { SupportedClass = UFluxPrimeSystemsConfiguration::StaticClass(); Submenu = TEXT("Configurations"); }
UFluxPrimeDebugFactory::UFluxPrimeDebugFactory() { SupportedClass = UFluxPrimeDebugConfiguration::StaticClass(); Submenu = TEXT("Configurations"); }
UFluxPrimeStoreFactory::UFluxPrimeStoreFactory() { SupportedClass = UFluxPrimeDataStoreConfiguration::StaticClass(); Submenu = TEXT("Configurations"); }
UFluxPrimeCatalogFactory::UFluxPrimeCatalogFactory() { SupportedClass = UFluxPrimeEntityCatalogConfiguration::StaticClass(); Submenu = TEXT("Configurations"); }
UFluxPrimeEntityFactory::UFluxPrimeEntityFactory() { SupportedClass = UFluxPrimeEntityConfiguration::StaticClass(); Submenu = TEXT("Entity"); }
UFluxPrimeEntityStateFactory::UFluxPrimeEntityStateFactory() { SupportedClass = UFluxPrimeStateConfiguration::StaticClass(); Submenu = TEXT("Entity"); }
UFluxPrimeVATFactory::UFluxPrimeVATFactory() { SupportedClass = UFluxPrimeAnimationData::StaticClass(); Submenu = TEXT("Entity"); }

UFluxPrimeWorkflowFactory::UFluxPrimeWorkflowFactory()
{
	bCreateNew = true;
	bEditAfterNew = false;
	bEditorImport = false;
	ImportPriority = -1;
}

uint32 UFluxPrimeWorkflowFactory::GetMenuCategories() const
{
	return UFluxPrimeAssetFactory::Category;
}

const TArray<FText>& UFluxPrimeWorkflowFactory::GetMenuCategorySubMenus() const
{
	static const TArray<FText> WorkflowSubmenus = {
		NSLOCTEXT("FluxPrime", "WorkflowsSubmenu", "Workflows")
	};
	return WorkflowSubmenus;
}

UObject* UFluxPrimeWorkflowFactory::FactoryCreateNew(UClass* Class, UObject* Parent, FName Name,
	EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return nullptr;
}

UFluxPrimeCreateEntityDraftFactory::UFluxPrimeCreateEntityDraftFactory()
{
	SupportedClass = UFluxPrimeEntityConfiguration::StaticClass();
}

FText UFluxPrimeCreateEntityDraftFactory::GetDisplayName() const
{
	return NSLOCTEXT("FluxPrime", "CreateEntityDraftFactory", "Create Entity Draft");
}

FText UFluxPrimeCreateEntityDraftFactory::GetToolTip() const
{
	return NSLOCTEXT("FluxPrime", "CreateEntityDraftFactoryTooltip",
		"Create unregistered State, Identity and optional VAT bundle assets.");
}

bool UFluxPrimeCreateEntityDraftFactory::ConfigureProperties()
{
	FluxPrimeAuthoringMenus::OpenDraftDialog({});
	return false;
}

UFluxPrimeCreateVATBundleFactory::UFluxPrimeCreateVATBundleFactory()
{
	SupportedClass = UFluxPrimeAnimationData::StaticClass();
}

FText UFluxPrimeCreateVATBundleFactory::GetDisplayName() const
{
	return NSLOCTEXT("FluxPrime", "CreateVATBundleFactory", "Create VAT Bundle");
}

FText UFluxPrimeCreateVATBundleFactory::GetToolTip() const
{
	return NSLOCTEXT("FluxPrime", "CreateVATBundleFactoryTooltip",
		"Create Animation DataAsset, shared BonePosition/BoneRotation textures in VAT/, and LOD0 BoneWeight + Material Instance in VAT/LOD0/.");
}

bool UFluxPrimeCreateVATBundleFactory::ConfigureProperties()
{
	FluxPrimeAuthoringMenus::OpenVATBundleDialog({});
	return false;
}
