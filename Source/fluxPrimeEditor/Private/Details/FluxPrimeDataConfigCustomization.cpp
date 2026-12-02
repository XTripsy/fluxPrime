// Copyright Epic Games, Inc. All Rights Reserved.

#include "Details/FluxPrimeDataConfigCustomization.h"

#include "Context/FluxPrimeConfigurationResolver.h"
#include "DetailWidgetRow.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IDetailChildrenBuilder.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Workbench/FluxPrimeWorkbenchSession.h"
#include "Editor.h"
#include "Textures/SlateIcon.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FluxPrimeDataConfigCustomization"

TSharedRef<IPropertyTypeCustomization> FFluxPrimeDataConfigCustomization::MakeInstance(TWeakPtr<FFluxPrimeWorkbenchSession> Session)
{
	auto Customization = MakeShared<FFluxPrimeDataConfigCustomization>();
	Customization->WeakSession = Session;
	return Customization;
}

void FFluxPrimeDataConfigCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle,
	FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	PropertyHandle = InPropertyHandle;
	TagHandle = InPropertyHandle->GetChildHandle(
		GET_MEMBER_NAME_CHECKED(FFluxPrimeDataConfig, EntityDataTag));
	TypeHandle = InPropertyHandle->GetChildHandle(
		GET_MEMBER_NAME_CHECKED(FFluxPrimeDataConfig, ExpectedStructType));

	HeaderRow
		.NameContent()
		[
			InPropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		[
			SNew(STextBlock)
			.Text(this, &FFluxPrimeDataConfigCustomization::GetSummaryText)
			.Font(CustomizationUtils.GetRegularFont())
			.ToolTipText(this, &FFluxPrimeDataConfigCustomization::GetConsumerText)
		];
}

void FFluxPrimeDataConfigCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle,
	IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	if (TagHandle.IsValid())
	{
		ChildBuilder.AddProperty(TagHandle.ToSharedRef());
	}

	if (TypeHandle.IsValid())
	{
		ChildBuilder.AddProperty(TypeHandle.ToSharedRef());
	}

	ChildBuilder.AddCustomRow(LOCTEXT("SchemaRow", "Schema"))
		.NameContent()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("SchemaLabel", "Schema"))
			.Font(CustomizationUtils.GetRegularFont())
		]
		.ValueContent()
		[
			SNew(STextBlock)
			.Text(this, &FFluxPrimeDataConfigCustomization::GetSchemaText)
			.Font(CustomizationUtils.GetRegularFont())
		];

	ChildBuilder.AddCustomRow(LOCTEXT("BindRow", "Bind from schema"))
		.NameContent()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("BindLabel", "Bind from schema"))
			.Font(CustomizationUtils.GetRegularFont())
			.ToolTipText(LOCTEXT("BindTooltip",
				"Sets the tag and the expected struct type together in one undoable action."))
		]
		.ValueContent()
		[
			SNew(SComboButton)
			.OnGetMenuContent(this, &FFluxPrimeDataConfigCustomization::BuildBindMenu)
			.IsEnabled(this, &FFluxPrimeDataConfigCustomization::CanBind)
			.ButtonContent()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("BindButton", "Select schema tag..."))
				.Font(CustomizationUtils.GetRegularFont())
			]
		];
}

const UFluxPrimeDataStoreConfiguration* FFluxPrimeDataConfigCustomization::GetSchema() const
{
	const auto Session = WeakSession.Pin();
	return Session ? Session->ResolveEffectiveDataStore() : nullptr;
}

FGameplayTag FFluxPrimeDataConfigCustomization::GetCurrentTag() const
{
	if (!TagHandle.IsValid()) return FGameplayTag();

	TArray<const void*> RawData;
	TagHandle->AccessRawData(RawData);
	if (RawData.Num() != 1 || !RawData[0]) return FGameplayTag();

	return *static_cast<const FGameplayTag*>(RawData[0]);
}

UScriptStruct* FFluxPrimeDataConfigCustomization::GetCurrentType() const
{
	if (!TypeHandle.IsValid()) return nullptr;

	UObject* Value = nullptr;
	TypeHandle->GetValue(Value);
	return Cast<UScriptStruct>(Value);
}

FText FFluxPrimeDataConfigCustomization::GetSummaryText() const
{
	const FGameplayTag Tag = GetCurrentTag();
	const UScriptStruct* Type = GetCurrentType();

	if (!Tag.IsValid())
	{
		return LOCTEXT("NoTag", "No tag");
	}

	return FText::FromString(FString::Printf(TEXT("%s  ->  %s"),
		*Tag.ToString(), Type ? *Type->GetName() : TEXT("no type")));
}

FText FFluxPrimeDataConfigCustomization::GetSchemaText() const
{
	const UFluxPrimeDataStoreConfiguration* Schema = GetSchema();
	if (!Schema)
	{
		return LOCTEXT("NoProfile", "Drop a DataStoreIdentity or ManagerConfiguration into Workbench to bind schema");
	}

	const FGameplayTag Tag = GetCurrentTag();
	if (!Tag.IsValid())
	{
		return LOCTEXT("NoTagToResolve", "Select a tag to see the declared type");
	}

	const FFluxPrimeDataConfigEditor* Entry = Schema->DataConfigEditors.FindByPredicate(
		[Tag](const FFluxPrimeDataConfigEditor& Candidate)
		{
			return Candidate.DataTag == Tag;
		});

	if (!Entry)
	{
		return FText::FromString(FString::Printf(
			TEXT("Tag '%s' is not declared by %s"), *Tag.ToString(), *Schema->GetName()));
	}

	return FText::FromString(FString::Printf(TEXT("%s  (server%s)"),
		Entry->StructType ? *Entry->StructType->GetName() : TEXT("no type"),
		Entry->AvailableOnLocalClient ? TEXT(", client") : TEXT(" only")));
}

FText FFluxPrimeDataConfigCustomization::GetConsumerText() const
{
	const UScriptStruct* Type = GetCurrentType();
	if (!Type)
	{
		return LOCTEXT("ConsumerUnknown",
			"The consumer type is not set. Pick a schema entry to bind it explicitly.");
	}

	return FText::FromString(FString::Printf(TEXT("Consumer requires %s"), *Type->GetName()));
}

TSharedRef<SWidget> FFluxPrimeDataConfigCustomization::BuildBindMenu()
{
	FMenuBuilder MenuBuilder(true, nullptr);

	const UFluxPrimeDataStoreConfiguration* Schema = GetSchema();
	if (!Schema || Schema->DataConfigEditors.IsEmpty())
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("NoSchemaEntries", "No schema entries in the active profile"),
			FText::GetEmpty(), FSlateIcon(), FUIAction());
		return MenuBuilder.MakeWidget();
	}

	for (const FFluxPrimeDataConfigEditor& Entry : Schema->DataConfigEditors)
	{
		if (!Entry.DataTag.IsValid()) continue;

		const FText Label = FText::FromString(FString::Printf(TEXT("%s  (%s%s)"),
			*Entry.DataTag.ToString(),
			Entry.StructType ? *Entry.StructType->GetName() : TEXT("no type"),
			Entry.AvailableOnLocalClient ? TEXT(", client") : TEXT(", server only")));

		MenuBuilder.AddMenuEntry(Label, FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateSP(this, &FFluxPrimeDataConfigCustomization::ApplyBinding,
				Entry.DataTag, Entry.StructType)));
	}

	return MenuBuilder.MakeWidget();
}

void FFluxPrimeDataConfigCustomization::ApplyBinding(const FGameplayTag Tag, UScriptStruct* Type)
{
	if (!CanBind()) return;
	const UFluxPrimeDataStoreConfiguration* Schema = GetSchema();
	if (!Schema || !Schema->DataConfigEditors.ContainsByPredicate([Tag, Type](const FFluxPrimeDataConfigEditor& Entry)
		{ return Entry.DataTag == Tag && Entry.StructType == Type; })) return;
	if (PropertyHandle->GetNumPerObjectValues() != 1) return;

	FScopedTransaction Transaction(LOCTEXT("BindTransaction", "Bind FluxPrime data config"));
	PropertyHandle->NotifyPreChange();

	TArray<void*> RawData;
	TagHandle->AccessRawData(RawData);
	if (RawData.Num() == 1 && RawData[0])
	{
		*static_cast<FGameplayTag*>(RawData[0]) = Tag;
	}

	TypeHandle->SetValue(Type);

	PropertyHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
	PropertyHandle->NotifyFinishedChangingProperties();
}

bool FFluxPrimeDataConfigCustomization::CanBind() const
{
	if (GEditor && GEditor->PlayWorld) return false;
	if (!PropertyHandle.IsValid() || !TagHandle.IsValid() || !TypeHandle.IsValid()) return false;
	if (PropertyHandle->GetNumPerObjectValues() != 1) return false;

	const UFluxPrimeDataStoreConfiguration* Schema = GetSchema();
	return Schema && !Schema->DataConfigEditors.IsEmpty();
}

#undef LOCTEXT_NAMESPACE
