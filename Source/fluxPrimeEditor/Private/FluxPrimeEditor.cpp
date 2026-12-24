// Copyright Epic Games, Inc. All Rights Reserved.

#include "FluxPrimeEditor.h"

#include "Details/FluxPrimeDataConfigCustomization.h"
#include "Details/FluxPrimeDataConfigEditorCustomization.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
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
	FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	PropertyEditor.RegisterCustomPropertyTypeLayout(
		DataConfigEditorStructName,
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FFluxPrimeDataConfigEditorCustomization::MakeInstance));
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
		if (!DataConfigEditorStructName.IsNone())
		{
			if (FPropertyEditorModule* PropertyEditor = FModuleManager::GetModulePtr<FPropertyEditorModule>(TEXT("PropertyEditor")))
			{
				PropertyEditor->UnregisterCustomPropertyTypeLayout(DataConfigEditorStructName);
			}
			DataConfigEditorStructName = NAME_None;
		}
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
