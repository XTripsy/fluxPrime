#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "FluxPrimeAssetFactory.generated.h"

UCLASS(Abstract)
class UFluxPrimeAssetFactory : public UFactory
{
	GENERATED_BODY()
public:
	UFluxPrimeAssetFactory();
	virtual FText GetDisplayName() const override;
	virtual uint32 GetMenuCategories() const override;
	virtual const TArray<FText>& GetMenuCategorySubMenus() const override;
	mutable TArray<FText> Submenus;
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
	static uint32 Category;
protected:
	FString Submenu;
};

UCLASS()
class UFluxPrimeModuleFactory : public UFluxPrimeAssetFactory
{
	GENERATED_BODY()
public: UFluxPrimeModuleFactory();
};
UCLASS()
class UFluxPrimeSystemsFactory : public UFluxPrimeAssetFactory
{
	GENERATED_BODY()
public: UFluxPrimeSystemsFactory();
};
UCLASS()
class UFluxPrimeDebugFactory : public UFluxPrimeAssetFactory
{
	GENERATED_BODY()
public: UFluxPrimeDebugFactory();
};
UCLASS()
class UFluxPrimeStoreFactory : public UFluxPrimeAssetFactory
{
	GENERATED_BODY()
public: UFluxPrimeStoreFactory();
};
UCLASS()
class UFluxPrimeCatalogFactory : public UFluxPrimeAssetFactory
{
	GENERATED_BODY()
public: UFluxPrimeCatalogFactory();
};

UCLASS()
class UFluxPrimeEntityFactory : public UFluxPrimeAssetFactory
{
	GENERATED_BODY()
public: UFluxPrimeEntityFactory();
};
UCLASS()
class UFluxPrimeEntityStateFactory : public UFluxPrimeAssetFactory
{
	GENERATED_BODY()
public: UFluxPrimeEntityStateFactory();
};
UCLASS()
class UFluxPrimeVATFactory : public UFluxPrimeAssetFactory
{
	GENERATED_BODY()
public: UFluxPrimeVATFactory();
};

/**
 * Lightweight dialog-triggering factory base that places multi-asset authoring workflows
 * inside the existing AssetTools-generated fluxPrime AddNew category without creating a
 * duplicate top-level fluxPrime submenu.
 */
UCLASS(Abstract)
class UFluxPrimeWorkflowFactory : public UFactory
{
	GENERATED_BODY()

public:
	UFluxPrimeWorkflowFactory();

	virtual uint32 GetMenuCategories() const override;
	virtual const TArray<FText>& GetMenuCategorySubMenus() const override;
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
};

UCLASS()
class UFluxPrimeCreateEntityDraftFactory : public UFluxPrimeWorkflowFactory
{
	GENERATED_BODY()

public:
	UFluxPrimeCreateEntityDraftFactory();

	virtual FText GetDisplayName() const override;
	virtual FText GetToolTip() const override;
	virtual bool ConfigureProperties() override;
};

UCLASS()
class UFluxPrimeCreateVATBundleFactory : public UFluxPrimeWorkflowFactory
{
	GENERATED_BODY()

public:
	UFluxPrimeCreateVATBundleFactory();

	virtual FText GetDisplayName() const override;
	virtual FText GetToolTip() const override;
	virtual bool ConfigureProperties() override;
};
