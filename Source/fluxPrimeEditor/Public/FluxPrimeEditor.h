// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

FLUXPRIMEEDITOR_API DECLARE_LOG_CATEGORY_EXTERN(LogFluxPrimeEditor, Log, All);

/**
 * Editor-only module for FluxPrime authoring tools.
 *
 * Startup stays free of Slate and Level Editor access so the module loads in
 * commandlets (-run=DataValidation). Interactive registrations are added by the
 * later phases through the editor lifecycle only.
 */
class FFluxPrimeEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static FFluxPrimeEditorModule& Get();
	static bool IsAvailable();

private:
	FName DataConfigEditorStructName = NAME_None;
	FName IntRangeStructName = NAME_None;
	FName FloatRangeStructName = NAME_None;
	bool bCustomizationsRegistered = false;
};
