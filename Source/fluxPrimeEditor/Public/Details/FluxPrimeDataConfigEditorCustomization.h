// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "IPropertyTypeCustomization.h"
#include "Styling/SlateColor.h"

class IPropertyHandle;
class UScriptStruct;

/**
 * Read-only header summary customization for FFluxPrimeDataConfigEditor elements
 * inside UFluxPrimeDataStoreConfiguration::DataConfigEditors.
 *
 * Displays the element's clean GameplayTag name, optional StructType short name,
 * and client availability on the collapsed array element header row while keeping
 * the default property name widget and expanded child properties unchanged.
 */
class FFluxPrimeDataConfigEditorCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();
	static FText FormatSummaryText(
		const FGameplayTag& DataTag,
		const UScriptStruct* StructType,
		bool bAvailableOnLocalClient);

	virtual void CustomizeHeader(
		TSharedRef<IPropertyHandle> InPropertyHandle,
		FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;

	virtual void CustomizeChildren(
		TSharedRef<IPropertyHandle> InPropertyHandle,
		IDetailChildrenBuilder& ChildBuilder,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;

private:
	FText GetSummaryText() const;
	FSlateColor GetSummaryColor() const;
	bool HasAssignedTag() const;

	TSharedPtr<IPropertyHandle> PropertyHandle;
	TSharedPtr<IPropertyHandle> DataTagHandle;
	TSharedPtr<IPropertyHandle> StructTypeHandle;
	TSharedPtr<IPropertyHandle> AvailableOnLocalClientHandle;
};
