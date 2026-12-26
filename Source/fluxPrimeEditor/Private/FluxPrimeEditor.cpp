// Copyright Epic Games, Inc. All Rights Reserved.

#include "FluxPrimeEditor.h"

#include "Details/FluxPrimeDataConfigCustomization.h"
#include "Details/FluxPrimeDataConfigEditorCustomization.h"
#include "Details/FluxPrimeRangeCustomization.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Data/FluxPrimeRangeTypes.h"
#include "Misc/CommandLine.h"
#include "PropertyEditorModule.h"
#include "Authoring/FluxPrimeAssetFactory.h"
#include "Authoring/FluxPrimeAuthoringMenus.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "ToolMenus.h"
#include "Misc/Parse.h"
#include "Workbench/FluxPrimeWorkbench.h"

DEFINE_LOG_CATEGORY(LogFluxPrimeEditor);
namespace { FDelegateHandle AuthoringMenuStartupHandle; }

void FFluxPrimeEditorModule::StartupModule()
{
	// Commandlet-safe: no Slate, ToolMenus, or Level Editor access here.
	if (IsRunningCommandlet() || FParse::Param(FCommandLine::Get(), TEXT("nullrhi")))
	{
		UE_LOG(LogFluxPrimeEditor, Log, TEXT("fluxPrimeEditor started in commandlet mode; interactive registrations skipped."));
		return;
	}

	bCustomizationsRegistered = true;
	DataConfigEditorStructName = FFluxPrimeDataConfigEditor::StaticStruct()->GetFName();
	IntRangeStructName = FFluxPrimeIntRange::StaticStruct()->GetFName();
	FloatRangeStructName = FFluxPrimeFloatRange::StaticStruct()->GetFName();
	FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	PropertyEditor.RegisterCustomPropertyTypeLayout(
		DataConfigEditorStructName,
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FFluxPrimeDataConfigEditorCustomization::MakeInstance));
	PropertyEditor.RegisterCustomPropertyTypeLayout(
		IntRangeStructName,
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FFluxPrimeIntRangeCustomization::MakeInstance));
	PropertyEditor.RegisterCustomPropertyTypeLayout(
		FloatRangeStructName,
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FFluxPrimeFloatRangeCustomization::MakeInstance));
	PropertyEditor.NotifyCustomizationModuleChanged();
	FluxPrimeWorkbench::Register();
	UFluxPrimeAssetFactory::Category = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get().RegisterAdvancedAssetCategory(TEXT("fluxPrime"), FText::FromString(TEXT("fluxPrime")));
	AuthoringMenuStartupHandle = UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateStatic(&FluxPrimeAuthoringMenus::Register));

	UE_LOG(LogFluxPrimeEditor, Log, TEXT("fluxPrimeEditor module started."));
}

void FFluxPrimeEditorModule::ShutdownModule()
{
	if (bCustomizationsRegistered)
	{
		if (FPropertyEditorModule* PropertyEditor = FModuleManager::GetModulePtr<FPropertyEditorModule>(TEXT("PropertyEditor")))
		{
			if (!DataConfigEditorStructName.IsNone())
			{
				PropertyEditor->UnregisterCustomPropertyTypeLayout(DataConfigEditorStructName);
			}
			if (!IntRangeStructName.IsNone())
			{
				PropertyEditor->UnregisterCustomPropertyTypeLayout(IntRangeStructName);
			}
			if (!FloatRangeStructName.IsNone())
			{
				PropertyEditor->UnregisterCustomPropertyTypeLayout(FloatRangeStructName);
			}
		}
		DataConfigEditorStructName = NAME_None;
		IntRangeStructName = NAME_None;
		FloatRangeStructName = NAME_None;
		UToolMenus::UnRegisterStartupCallback(AuthoringMenuStartupHandle);
		FluxPrimeAuthoringMenus::Unregister();
		FluxPrimeWorkbench::Unregister();
	}
	bCustomizationsRegistered = false;

	UE_LOG(LogFluxPrimeEditor, Log, TEXT("fluxPrimeEditor module shut down."));
}

FFluxPrimeEditorModule& FFluxPrimeEditorModule::Get()
{
	return FModuleManager::LoadModuleChecked<FFluxPrimeEditorModule>(TEXT("fluxPrimeEditor"));
}

bool FFluxPrimeEditorModule::IsAvailable()
{
	return FModuleManager::Get().IsModuleLoaded(TEXT("fluxPrimeEditor"));
}

IMPLEMENT_MODULE(FFluxPrimeEditorModule, fluxPrimeEditor)
