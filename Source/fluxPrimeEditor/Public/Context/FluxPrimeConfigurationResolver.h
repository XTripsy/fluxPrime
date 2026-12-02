// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/FluxPrimeEditorTypes.h"
#include "FluxPrimeConfigurationResolver.generated.h"

class UFluxPrimeModuleConfiguration;
class UFluxPrimeEntityCatalogConfiguration;
class UFluxPrimeDebugConfiguration;
class UFluxPrimeDataStoreConfiguration;
class UFluxPrimeSystemsConfiguration;
class UFluxPrimeCrowdsManager;
struct FFluxPrimeAuthoringProfile;

/**
 * Everything the editor tools read from one authoring profile.
 *
 * Resolution is read-only: it loads soft references and inspects module
 * fragments without modifying any package.
 */
USTRUCT(BlueprintType)
struct FLUXPRIMEEDITOR_API FFluxPrimeResolvedProfile
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Context")
	FName ProfileName;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Context")
	TObjectPtr<UFluxPrimeModuleConfiguration> ManagerConfiguration = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Context")
	TObjectPtr<UFluxPrimeEntityCatalogConfiguration> EntityCatalog = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Context")
	TObjectPtr<UFluxPrimeDebugConfiguration> DebugConfiguration = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Context")
	TObjectPtr<UFluxPrimeDataStoreConfiguration> DataStoreIdentity = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Context")
	TObjectPtr<UFluxPrimeSystemsConfiguration> SystemsConfiguration = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Context")
	int32 DataModuleIndex = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Context")
	int32 SystemsModuleIndex = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Context")
	int32 SpawnerModuleIndex = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Context")
	TArray<FFluxPrimeDiagnostic> Diagnostics;

	bool HasErrors() const;
	bool HasWarnings() const;
	int32 CountErrors() const;

	/** True when every required part resolved and no error was reported. */
	bool IsComplete() const;

	void AddDiagnostic(FFluxPrimeDiagnostic Diagnostic);
	void AddDiagnostic(EFluxPrimeDiagnosticSeverity Severity, FName Code, const FString& Message,
		EFluxPrimeValidationRole Role = EFluxPrimeValidationRole::Any, const UObject* Asset = nullptr,
		const FString& Field = FString(), const FString& Correction = FString());
};

/**
 * Resolves an authoring profile into manager, catalog, systems, and datastore.
 *
 * Failures are reported as diagnostics. An incomplete optional context (the
 * debug observer) is a warning and is not validated.
 */
class FLUXPRIMEEDITOR_API FFluxPrimeConfigurationResolver
{
public:
	static FFluxPrimeResolvedProfile ResolveProfile(const FFluxPrimeAuthoringProfile& Profile);
	static FFluxPrimeResolvedProfile ResolveObjects(UFluxPrimeModuleConfiguration* Manager,
		UFluxPrimeEntityCatalogConfiguration* Catalog, UFluxPrimeDebugConfiguration* Debug = nullptr,
		FName ProfileName = NAME_None);
	static FFluxPrimeResolvedProfile ResolveFromManager(const UFluxPrimeCrowdsManager& Manager,
		FName ProfileName = NAME_None);

	/** Locates the data, systems, and spawner fragments and validates their order. */
	static void ResolveModuleFragments(FFluxPrimeResolvedProfile& Out);

	/**
	 * Resolves every profile listed in RequiredProfiles. CI fails when a required
	 * profile is missing or cannot resolve.
	 */
	static bool AreRequiredProfilesResolvable(TArray<FFluxPrimeDiagnostic>& OutDiagnostics,
		TArray<FName>* OutMissingProfiles = nullptr);
};
