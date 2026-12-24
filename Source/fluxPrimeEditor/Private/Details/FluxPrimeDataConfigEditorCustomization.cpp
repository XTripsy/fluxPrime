// Copyright Epic Games, Inc. All Rights Reserved.

#include "Details/FluxPrimeDataConfigEditorCustomization.h"

#include "DetailWidgetRow.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "IDetailChildrenBuilder.h"
#include "PropertyHandle.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FluxPrimeDataConfigEditorCustomization"

namespace
{
	FText FormatSummaryParts(
		const FString& TagText,
		const FString& StructText,
		const FString& AvailabilityText)
	{
		static const TCHAR* Separator = TEXT("  \u2022  ");

		FString Summary = TagText;
		if (!StructText.IsEmpty())
		{
			Summary += Separator;
			Summary += StructText;
		}
		if (!AvailabilityText.IsEmpty())
		{
			Summary += Separator;
			Summary += AvailabilityText;
		}

		return FText::FromString(Summary);
	}
}

TSharedRef<IPropertyTypeCustomization> FFluxPrimeDataConfigEditorCustomization::MakeInstance()
{
	return MakeShared<FFluxPrimeDataConfigEditorCustomization>();
}

FText FFluxPrimeDataConfigEditorCustomization::FormatSummaryText(
	const FGameplayTag& DataTag,
	const UScriptStruct* StructType,
	const bool bAvailableOnLocalClient)
{
	const FString TagText = DataTag.IsValid()
		? DataTag.ToString()
		: LOCTEXT("UnassignedTag", "Unassigned").ToString();
	const FString StructText = StructType ? StructType->GetName() : FString();
	const FString AvailabilityText = bAvailableOnLocalClient
		? LOCTEXT("ClientAvailability", "Client").ToString()
		: LOCTEXT("ServerOnlyAvailability", "Server only").ToString();

	return FormatSummaryParts(TagText, StructText, AvailabilityText);
}

void FFluxPrimeDataConfigEditorCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> InPropertyHandle,
	FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	PropertyHandle = InPropertyHandle;
	DataTagHandle = InPropertyHandle->GetChildHandle(
		GET_MEMBER_NAME_CHECKED(FFluxPrimeDataConfigEditor, DataTag));
	StructTypeHandle = InPropertyHandle->GetChildHandle(
		GET_MEMBER_NAME_CHECKED(FFluxPrimeDataConfigEditor, StructType));
	AvailableOnLocalClientHandle = InPropertyHandle->GetChildHandle(
		GET_MEMBER_NAME_CHECKED(FFluxPrimeDataConfigEditor, AvailableOnLocalClient));

	HeaderRow
		.NameContent()
		[
			InPropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		.MinDesiredWidth(0.0f)
		.MaxDesiredWidth(0.0f)
		.HAlign(HAlign_Fill)
		[
			SNew(STextBlock)
			.Text(this, &FFluxPrimeDataConfigEditorCustomization::GetSummaryText)
			.ToolTipText(this, &FFluxPrimeDataConfigEditorCustomization::GetSummaryText)
			.Font(CustomizationUtils.GetRegularFont())
			.ColorAndOpacity(this, &FFluxPrimeDataConfigEditorCustomization::GetSummaryColor)
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
		];
}

void FFluxPrimeDataConfigEditorCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> InPropertyHandle,
	IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	uint32 NumChildren = 0;
	if (InPropertyHandle->GetNumChildren(NumChildren) != FPropertyAccess::Success)
	{
		return;
	}

	for (uint32 ChildIndex = 0; ChildIndex < NumChildren; ++ChildIndex)
	{
		if (TSharedPtr<IPropertyHandle> ChildHandle = InPropertyHandle->GetChildHandle(ChildIndex))
		{
			ChildBuilder.AddProperty(ChildHandle.ToSharedRef());
		}
	}
}

FText FFluxPrimeDataConfigEditorCustomization::GetSummaryText() const
{
	if (!PropertyHandle.IsValid() || !PropertyHandle->IsValidHandle())
	{
		return FText::GetEmpty();
	}

	FString TagText = LOCTEXT("UnassignedTag", "Unassigned").ToString();
	if (DataTagHandle.IsValid() && DataTagHandle->IsValidHandle())
	{
		TArray<const void*> RawData;
		DataTagHandle->AccessRawData(RawData);

		bool bFoundAny = false;
		bool bMultipleTags = false;
		FGameplayTag FirstTag;

		for (const void* RawPtr : RawData)
		{
			if (!RawPtr)
			{
				continue;
			}

			const FGameplayTag& Candidate = *static_cast<const FGameplayTag*>(RawPtr);
			if (!bFoundAny)
			{
				FirstTag = Candidate;
				bFoundAny = true;
			}
			else if (Candidate != FirstTag)
			{
				bMultipleTags = true;
				break;
			}
		}

		if (bMultipleTags)
		{
			TagText = LOCTEXT("MultipleValues", "Multiple Values").ToString();
		}
		else if (bFoundAny && FirstTag.IsValid())
		{
			TagText = FirstTag.ToString();
		}
	}

	FString StructText;
	if (StructTypeHandle.IsValid() && StructTypeHandle->IsValidHandle())
	{
		UObject* StructObject = nullptr;
		const FPropertyAccess::Result StructResult = StructTypeHandle->GetValue(StructObject);
		if (StructResult == FPropertyAccess::MultipleValues)
		{
			StructText = LOCTEXT("MultipleValues", "Multiple Values").ToString();
		}
		else if (StructResult == FPropertyAccess::Success)
		{
			if (const UScriptStruct* StructType = Cast<UScriptStruct>(StructObject))
			{
				StructText = StructType->GetName();
			}
		}
	}

	FString AvailabilityText;
	if (AvailableOnLocalClientHandle.IsValid() && AvailableOnLocalClientHandle->IsValidHandle())
	{
		bool bAvailableOnLocalClient = false;
		const FPropertyAccess::Result AvailabilityResult = AvailableOnLocalClientHandle->GetValue(bAvailableOnLocalClient);
		if (AvailabilityResult == FPropertyAccess::MultipleValues)
		{
			AvailabilityText = LOCTEXT("MultipleValues", "Multiple Values").ToString();
		}
		else if (AvailabilityResult == FPropertyAccess::Success)
		{
			AvailabilityText = bAvailableOnLocalClient
				? LOCTEXT("ClientAvailability", "Client").ToString()
				: LOCTEXT("ServerOnlyAvailability", "Server only").ToString();
		}
	}

	return FormatSummaryParts(TagText, StructText, AvailabilityText);
}

FSlateColor FFluxPrimeDataConfigEditorCustomization::GetSummaryColor() const
{
	return HasAssignedTag() ? FSlateColor::UseForeground() : FSlateColor::UseSubduedForeground();
}

bool FFluxPrimeDataConfigEditorCustomization::HasAssignedTag() const
{
	if (!DataTagHandle.IsValid() || !DataTagHandle->IsValidHandle())
	{
		return false;
	}

	TArray<const void*> RawData;
	DataTagHandle->AccessRawData(RawData);
	for (const void* RawPtr : RawData)
	{
		if (RawPtr && static_cast<const FGameplayTag*>(RawPtr)->IsValid())
		{
			return true;
		}
	}

	return false;
}

#undef LOCTEXT_NAMESPACE
