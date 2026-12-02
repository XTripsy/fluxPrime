#include "Authoring/FluxPrimeAssetFactory.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "Domains/Crowds/Configurations/ManagerConfiguration.h"
#include "Domains/Crowds/Configurations/SystemsConfiguration.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Framework/Data/FluxPrimeDataStoreIdentity.h"
#include "Framework/Data/FluxPrimeEntityCatalogIdentity.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"

uint32 UFluxPrimeAssetFactory::Category = 0;
UFluxPrimeAssetFactory::UFluxPrimeAssetFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
}
FText UFluxPrimeAssetFactory::GetDisplayName() const
{
	if (SupportedClass == UManagerConfiguration::StaticClass()) return NSLOCTEXT("FluxPrime", "ManagerFactory", "Manager Configuration");
	if (SupportedClass == USystemsConfiguration::StaticClass()) return NSLOCTEXT("FluxPrime", "SystemsFactory", "Systems Configuration");
	if (SupportedClass == UFluxPrimeDebugConfiguration::StaticClass()) return NSLOCTEXT("FluxPrime", "DebugFactory", "Debug Configuration");
	if (SupportedClass == UFluxPrimeDataStoreIdentity::StaticClass()) return NSLOCTEXT("FluxPrime", "StoreFactory", "Data Store Identity");
	if (SupportedClass == UFluxPrimeEntityCatalogIdentity::StaticClass()) return NSLOCTEXT("FluxPrime", "CatalogFactory", "Entity Catalog Identity");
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
UFluxPrimeManagerFactory::UFluxPrimeManagerFactory() { SupportedClass = UManagerConfiguration::StaticClass(); Submenu = TEXT("Configurations"); }
UFluxPrimeSystemsFactory::UFluxPrimeSystemsFactory() { SupportedClass = USystemsConfiguration::StaticClass(); Submenu = TEXT("Configurations"); }
UFluxPrimeDebugFactory::UFluxPrimeDebugFactory() { SupportedClass = UFluxPrimeDebugConfiguration::StaticClass(); Submenu = TEXT("Configurations"); }
UFluxPrimeStoreFactory::UFluxPrimeStoreFactory() { SupportedClass = UFluxPrimeDataStoreIdentity::StaticClass(); Submenu = TEXT("Core Data"); }
UFluxPrimeCatalogFactory::UFluxPrimeCatalogFactory() { SupportedClass = UFluxPrimeEntityCatalogIdentity::StaticClass(); Submenu = TEXT("Core Data"); }
UFluxPrimeVATFactory::UFluxPrimeVATFactory() { SupportedClass = UFluxPrimeAnimationData::StaticClass(); Submenu = TEXT("Entity & Visual"); }
