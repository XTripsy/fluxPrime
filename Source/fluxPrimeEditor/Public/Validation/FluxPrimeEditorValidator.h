// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "EditorValidatorBase.h"
#include "FluxPrimeEditorValidator.generated.h"

/**
 * Adapter that lets `-run=DataValidation` use the same validation service as
 * the Workbench and Register to Catalog.
 */
UCLASS()
class UFluxPrimeEditorValidator : public UEditorValidatorBase
{
	GENERATED_BODY()

public:
	UFluxPrimeEditorValidator();

	virtual bool CanValidateAsset_Implementation(const FAssetData& InAssetData, UObject* InObject,
		FDataValidationContext& InContext) const override;

	virtual EDataValidationResult ValidateLoadedAsset_Implementation(const FAssetData& InAssetData,
		UObject* InAsset, FDataValidationContext& Context) override;
};

/**
 * Explicit CI gate for the profiles recorded in the FluxPrime editor settings.
 *
 * `-run=FluxPrimeProfileCheck` fails when a required profile is missing or
 * cannot resolve. `-strict` also fails on validation errors.
 */
UCLASS()
class UFluxPrimeProfileCheckCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UFluxPrimeProfileCheckCommandlet();

	virtual int32 Main(const FString& Params) override;
};
