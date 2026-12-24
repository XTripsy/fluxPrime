// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Details/FluxPrimeDataConfigEditorCustomization.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeDataConfigEditorSummaryTest,
	"FluxPrime.Editor.Details.DataConfigEditorSummary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeDataConfigEditorSummaryTest::RunTest(const FString& Parameters)
{
	const UScriptStruct* ElementStruct = FFluxPrimeDataConfigEditor::StaticStruct();
	TestNotNull(TEXT("FFluxPrimeDataConfigEditor StaticStruct resolves"), ElementStruct);
	if (!ElementStruct)
	{
		return false;
	}

	TestNotNull(TEXT("DataConfigEditors array property exists"),
		FindFProperty<FArrayProperty>(UFluxPrimeDataStoreConfiguration::StaticClass(),
			GET_MEMBER_NAME_CHECKED(UFluxPrimeDataStoreConfiguration, DataConfigEditors)));
	TestNotNull(TEXT("DataTag property exists"),
		FindFProperty<FStructProperty>(ElementStruct,
			GET_MEMBER_NAME_CHECKED(FFluxPrimeDataConfigEditor, DataTag)));
	TestNotNull(TEXT("StructType property exists"),
		FindFProperty<FObjectPropertyBase>(ElementStruct,
			GET_MEMBER_NAME_CHECKED(FFluxPrimeDataConfigEditor, StructType)));
	TestNotNull(TEXT("AvailableOnLocalClient property exists"),
		FindFProperty<FBoolProperty>(ElementStruct,
			GET_MEMBER_NAME_CHECKED(FFluxPrimeDataConfigEditor, AvailableOnLocalClient)));

	const TSharedPtr<IPropertyTypeCustomization> Instance =
		FFluxPrimeDataConfigEditorCustomization::MakeInstance();
	TestTrue(TEXT("Customization instance constructs cleanly in headless mode"), Instance.IsValid());

	const FGameplayTag ValidTag = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"), false);
	const UScriptStruct* VectorStruct = TBaseStructure<FVector>::Get();
	const FString ExpectedSeparator = TEXT("  \u2022  ");

	if (ValidTag.IsValid())
	{
		const FString ServerOnlySummary = FFluxPrimeDataConfigEditorCustomization::FormatSummaryText(
			ValidTag, VectorStruct, false).ToString();
		TestEqual(TEXT("Valid tag + struct + server only summary"),
			ServerOnlySummary,
			FString::Printf(TEXT("%s%sVector%sServer only"),
				*ValidTag.ToString(), *ExpectedSeparator, *ExpectedSeparator));
		TestFalse(TEXT("Summary never exposes raw TagName export syntax"),
			ServerOnlySummary.Contains(TEXT("TagName=")));

		const FString ClientSummary = FFluxPrimeDataConfigEditorCustomization::FormatSummaryText(
			ValidTag, VectorStruct, true).ToString();
		TestEqual(TEXT("Valid tag + struct + client summary"),
			ClientSummary,
			FString::Printf(TEXT("%s%sVector%sClient"),
				*ValidTag.ToString(), *ExpectedSeparator, *ExpectedSeparator));

		const FString NoStructSummary = FFluxPrimeDataConfigEditorCustomization::FormatSummaryText(
			ValidTag, nullptr, false).ToString();
		TestEqual(TEXT("Valid tag + null struct summary omits empty struct segment"),
			NoStructSummary,
			FString::Printf(TEXT("%s%sServer only"), *ValidTag.ToString(), *ExpectedSeparator));
	}

	const FString UnassignedEmptySummary = FFluxPrimeDataConfigEditorCustomization::FormatSummaryText(
		FGameplayTag(), nullptr, false).ToString();
	TestEqual(TEXT("Empty tag + null struct renders Unassigned"),
		UnassignedEmptySummary,
		FString::Printf(TEXT("Unassigned%sServer only"), *ExpectedSeparator));
	TestFalse(TEXT("Unassigned summary never exposes raw TagName export syntax"),
		UnassignedEmptySummary.Contains(TEXT("TagName=")));

	const FString UnassignedClientSummary = FFluxPrimeDataConfigEditorCustomization::FormatSummaryText(
		FGameplayTag(), VectorStruct, true).ToString();
	TestEqual(TEXT("Empty tag + struct + client renders Unassigned with suffixes"),
		UnassignedClientSummary,
		FString::Printf(TEXT("Unassigned%sVector%sClient"), *ExpectedSeparator, *ExpectedSeparator));

	return true;
}

#endif
