// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Context/FluxPrimeConfigurationResolver.h"
#include "Types/FluxPrimeEditorTypes.h"
#include "FluxPrimeValidationService.generated.h"

class UFluxPrimeAnimationData;
class UFluxPrimeBaseEntityConfiguration;
class UFluxPrimeDataStoreConfiguration;
class UFluxPrimeEntityCatalogConfiguration;
class UFluxPrimeStateConfiguration;
class UFluxPrimeModuleConfiguration;
class UFluxPrimeSystemsConfiguration;
struct FFluxPrimeArchetypeEntityCatalog;

/** Result of one validation pass. Errors block catalog registration. */
USTRUCT(BlueprintType)
struct FLUXPRIMEEDITOR_API FFluxPrimeValidationReport
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Validation")
	FName ProfileName;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Validation")
	EFluxPrimeValidationRole Role = EFluxPrimeValidationRole::Any;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Validation")
	TArray<FFluxPrimeDiagnostic> Diagnostics;

	bool HasErrors() const;
	bool HasWarnings() const;
	int32 CountErrors() const;
	int32 CountWarnings() const;

	void Add(FFluxPrimeDiagnostic Diagnostic);
	void Add(EFluxPrimeDiagnosticSeverity Severity, FName Code, const FString& Message,
		EFluxPrimeValidationRole Role = EFluxPrimeValidationRole::Any, const UObject* Asset = nullptr,
		const FString& Field = FString(), const FString& Correction = FString());
	void Append(const TArray<FFluxPrimeDiagnostic>& InDiagnostics);
	void Append(const FFluxPrimeValidationReport& Other);

	FString ToSummary() const;
};

/**
 * Global state and notify tables the manager builds from the whole catalog.
 *
 * State ids travel in int8 buffers, so the table is capped at 128. Notify ids
 * are built from every VAT entry, first occurrence wins.
 */
struct FLUXPRIMEEDITOR_API FFluxPrimeGlobalRegistry
{
	TArray<FGameplayTag> StateTags;
	TArray<FGameplayTag> NotifyTags;
	TMap<FGameplayTag, int32> StateIds;
	TMap<FGameplayTag, int32> NotifyIds;

	void Build(const UFluxPrimeEntityCatalogConfiguration* Catalog);
	bool HasState(FGameplayTag Tag) const { return StateIds.Contains(Tag); }
	bool HasNotify(FGameplayTag Tag) const { return NotifyIds.Contains(Tag); }
};

/**
 * Read-only validation for the authoring workflow.
 *
 * The same service backs the Workbench, Register to Catalog, and the
 * UEditorValidatorBase adapter so every entry point agrees.
 */
class FLUXPRIMEEDITOR_API FFluxPrimeValidationService
{
public:
	/** Validates the resolved context for both roles plus the role-independent rules. */
	static FFluxPrimeValidationReport Validate(const FFluxPrimeResolvedProfile& Context);

	/** Validates one role. Role-independent findings are included once. */
	static FFluxPrimeValidationReport ValidateRole(const FFluxPrimeResolvedProfile& Context,
		EFluxPrimeValidationRole Role);

	/** Local checks for a draft entity before it is added to a catalog. */
	static FFluxPrimeValidationReport ValidateDraft(const UFluxPrimeBaseEntityConfiguration* Identity,
		const TSet<FGameplayTag>& KnownStateTags);

	/** Validates a candidate catalog (existing entries plus the candidate) before mutation. */
	static FFluxPrimeValidationReport ValidateCandidateCatalog(const FFluxPrimeResolvedProfile& Context,
		const UFluxPrimeEntityCatalogConfiguration* CandidateCatalog);

	/** Checks one entry against the catalog position and the resolved schema. */
	static FFluxPrimeValidationReport ValidateCatalogEntry(const FFluxPrimeResolvedProfile& Context,
		const FFluxPrimeArchetypeEntityCatalog& Entry, int32 CatalogIndex,
		const FFluxPrimeGlobalRegistry& Registry);
};
