// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IPropertyTypeCustomization.h"
#include "GameplayTagContainer.h"

struct FFluxPrimeWorkbenchSession;
class IPropertyHandle;
class UFluxPrimeDataStoreConfiguration;
class UScriptStruct;

/**
 * Assisted datastore binding for FFluxPrimeDataConfig.
 *
 * Shows the type the schema declares, the type the consumer requires, and the
 * roles where the buffer exists. ExpectedStructType is written only when the
 * author explicitly picks an entry from the "Bind from schema" menu; opening
 * Details, validating, or inspecting multiple objects never mutates the value.
 */
class FFluxPrimeDataConfigCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance(TWeakPtr<FFluxPrimeWorkbenchSession> Session);

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;

	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle,
		IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;

private:
	const UFluxPrimeDataStoreConfiguration* GetSchema() const;
	FGameplayTag GetCurrentTag() const;
	UScriptStruct* GetCurrentType() const;

	FText GetSummaryText() const;
	FText GetSchemaText() const;
	FText GetConsumerText() const;

	TSharedRef<SWidget> BuildBindMenu();
	void ApplyBinding(FGameplayTag Tag, UScriptStruct* Type);
	bool CanBind() const;

	TWeakPtr<FFluxPrimeWorkbenchSession> WeakSession;
	TSharedPtr<IPropertyHandle> PropertyHandle;
	TSharedPtr<IPropertyHandle> TagHandle;
	TSharedPtr<IPropertyHandle> TypeHandle;
};
