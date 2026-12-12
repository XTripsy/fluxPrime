// Copyright Epic Games, Inc. All Rights Reserved.

#include "Validation/FluxPrimeEditorValidator.h"

#include "AssetRegistry/AssetData.h"
#include "Context/FluxPrimeConfigurationResolver.h"
#include "DataValidationModule.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "FluxPrimeEditor.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "Validation/FluxPrimeValidationService.h"

namespace
{
	bool IsFluxPrimeAsset(const UObject* Asset)
	{
		return Asset && (Asset->IsA<UFluxPrimeModuleConfiguration>() ||
			Asset->IsA<UFluxPrimeEntityCatalogConfiguration>() ||
			Asset->IsA<UFluxPrimeDataStoreConfiguration>() ||
			Asset->IsA<UFluxPrimeSystemsConfiguration>() ||
			Asset->IsA<UFluxPrimeStateConfiguration>() ||
			Asset->IsA<UFluxPrimeAnimationData>() ||
			Asset->IsA<UFluxPrimeBaseEntityConfiguration>() ||
			Asset->IsA<UFluxPrimeDebugConfiguration>());
	}

	bool IsAssetRelevantToProfile(const FFluxPrimeResolvedProfile& Context, const UObject* Asset)
	{
		if (!Asset) return false;
		if (Asset == Context.ManagerConfiguration || Asset == Context.EntityCatalog ||
			Asset == Context.DataStoreIdentity || Asset == Context.SystemsConfiguration ||
			Asset == Context.DebugConfiguration)
		{
			return true;
		}

		if (!Context.EntityCatalog) return false;

		const FSoftObjectPath AssetPath(Asset);
		for (const FFluxPrimeArchetypeEntityCatalog& Entry : Context.EntityCatalog->ArchetypeEntityCatalog)
		{
			const UFluxPrimeBaseEntityConfiguration* Identity = Entry.EntityIdentity;
			if (!Identity) continue;
			if (Asset == Identity) return true;
			if (Asset == Identity->StateIdentity) return true;
			if (Asset == Identity->DataStoreIdentity) return true;

			TArray<FFluxPrimeConfigReference> References;
			Identity->GetConfigurationReferences(References);
			for (const FFluxPrimeConfigReference& Ref : References)
			{
				if (Ref.Asset.IsValid() && Ref.Asset == AssetPath) return true;
			}
		}

		return false;
	}

	FText DiagnosticText(const FFluxPrimeDiagnostic& Diagnostic, const FName ProfileName)
	{
		return FText::FromString(FString::Printf(TEXT("[%s] %s: %s%s"),
			*ProfileName.ToString(), *Diagnostic.Code.ToString(), *Diagnostic.Message,
			Diagnostic.Correction.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" Fix: %s"), *Diagnostic.Correction)));
	}
}

UFluxPrimeEditorValidator::UFluxPrimeEditorValidator()
{
	bIsEnabled = true;
	bOnlyPrintCustomMessage = true;
}

bool UFluxPrimeEditorValidator::CanValidateAsset_Implementation(const FAssetData& InAssetData, UObject* InObject,
	FDataValidationContext& InContext) const
{
	// Only claim assets that some profile actually governs; ValidateLoadedAsset reports
	// NotValidated otherwise, which trips an engine ensure during save validation.
	if (!IsFluxPrimeAsset(InObject)) return false;
	const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>();
	if (!Settings) return false;
	for (const FFluxPrimeAuthoringProfile& Profile : Settings->Profiles)
	{
		if (IsAssetRelevantToProfile(FFluxPrimeConfigurationResolver::ResolveProfile(Profile), InObject))
		{
			return true;
		}
	}
	return false;
}

EDataValidationResult UFluxPrimeEditorValidator::ValidateLoadedAsset_Implementation(const FAssetData& InAssetData,
	UObject* InAsset, FDataValidationContext& Context)
{
	const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>();
	if (!Settings)
	{
		AssetFails(InAsset, FText::FromString(TEXT("FluxPrime editor settings are unavailable.")));
		return EDataValidationResult::Invalid;
	}

	bool bValidated = false;
	EDataValidationResult Result = EDataValidationResult::Valid;

	for (const FFluxPrimeAuthoringProfile& Profile : Settings->Profiles)
	{
		const FFluxPrimeResolvedProfile Resolved = FFluxPrimeConfigurationResolver::ResolveProfile(Profile);
		if (!IsAssetRelevantToProfile(Resolved, InAsset)) continue;

		bValidated = true;
		const FFluxPrimeValidationReport Report = FFluxPrimeValidationService::Validate(Resolved);

		for (const FFluxPrimeDiagnostic& Diagnostic : Report.Diagnostics)
		{
			const FText Message = DiagnosticText(Diagnostic, Profile.ProfileName);
			if (Diagnostic.IsError())
			{
				AssetFails(InAsset, Message);
				Result = EDataValidationResult::Invalid;
			}
			else if (Diagnostic.IsWarning())
			{
				AssetWarning(InAsset, Message);
			}
		}
	}

	if (!bValidated)
	{
		UE_LOG(LogFluxPrimeEditor, Verbose,
			TEXT("Data validation skipped %s: no FluxPrime profile references it."), *InAssetData.GetObjectPathString());
		return EDataValidationResult::NotValidated;
	}

	if (Result == EDataValidationResult::Valid)
	{
		AssetPasses(InAsset);
	}

	return Result;
}

UFluxPrimeProfileCheckCommandlet::UFluxPrimeProfileCheckCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UFluxPrimeProfileCheckCommandlet::Main(const FString& Params)
{
	const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>();
	if (!Settings)
	{
		UE_LOG(LogFluxPrimeEditor, Error, TEXT("FluxPrime profile check: settings are unavailable."));
		return 1;
	}

	TArray<FFluxPrimeDiagnostic> Diagnostics;
	TArray<FName> MissingProfiles;
	const bool bResolved = FFluxPrimeConfigurationResolver::AreRequiredProfilesResolvable(
		Diagnostics, &MissingProfiles);

	int32 ResolutionErrors = 0;
	for (const FFluxPrimeDiagnostic& Diagnostic : Diagnostics)
	{
		if (!Diagnostic.IsError()) continue;
		++ResolutionErrors;
		UE_LOG(LogFluxPrimeEditor, Error, TEXT("[%s] %s: %s"),
			*Diagnostic.Code.ToString(), *Diagnostic.Message,
			Diagnostic.Correction.IsEmpty() ? TEXT("") : *Diagnostic.Correction);
	}

	if (!bResolved)
	{
		for (const FName Missing : MissingProfiles)
		{
			UE_LOG(LogFluxPrimeEditor, Error, TEXT("Required profile '%s' is missing or cannot resolve."),
				*Missing.ToString());
		}
	}

	const bool bStrict = FParse::Param(*Params, TEXT("strict"));
	int32 ValidationErrors = 0;

	for (const FName Required : Settings->RequiredProfiles)
	{
		const FFluxPrimeAuthoringProfile* Profile = Settings->FindProfile(Required);
		if (!Profile) continue;

		const FFluxPrimeResolvedProfile Resolved = FFluxPrimeConfigurationResolver::ResolveProfile(*Profile);
		const FFluxPrimeValidationReport Report = FFluxPrimeValidationService::Validate(Resolved);
		for (const FFluxPrimeDiagnostic& Diagnostic : Report.Diagnostics)
		{
			if (!Diagnostic.IsError()) continue;
			++ValidationErrors;
			if (bStrict)
			{
				UE_LOG(LogFluxPrimeEditor, Error, TEXT("[%s][%s] %s"),
					*Required.ToString(), *Diagnostic.Code.ToString(), *Diagnostic.Message);
			}
			else
			{
				UE_LOG(LogFluxPrimeEditor, Warning, TEXT("[%s][%s] %s"),
					*Required.ToString(), *Diagnostic.Code.ToString(), *Diagnostic.Message);
			}
		}
	}

	UE_LOG(LogFluxPrimeEditor, Display,
		TEXT("FluxPrime profile check: required=%d resolutionErrors=%d validationErrors=%d strict=%s"),
		Settings->RequiredProfiles.Num(), ResolutionErrors, ValidationErrors, bStrict ? TEXT("true") : TEXT("false"));

	if (!bResolved) return 1;
	if (bStrict && ValidationErrors > 0) return 1;
	return 0;
}
