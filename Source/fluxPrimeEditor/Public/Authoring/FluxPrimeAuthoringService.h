#pragma once

#include "CoreMinimal.h"
#include "Context/FluxPrimeConfigurationResolver.h"
#include "Validation/FluxPrimeValidationService.h"

class UFluxPrimeBaseIdentity;
class UFluxPrimeStateIdentity;
class UFluxPrimeAnimationData;

struct FLUXPRIMEEDITOR_API FFluxPrimeDraftRequest
{
	FString PackagePath;
	FString Name;
	bool bCreateVAT = false;
	TSoftObjectPtr<UFluxPrimeBaseIdentity> IdentityTemplate;
	TSoftObjectPtr<UFluxPrimeStateIdentity> StateTemplate;
	TSoftObjectPtr<UFluxPrimeAnimationData> Animation;
};

struct FLUXPRIMEEDITOR_API FFluxPrimeAuthoringResult
{
	bool bSucceeded = false;
	FString Error;
	TArray<UObject*> CreatedAssets;
	TArray<FString> RemainingPaths;
	FFluxPrimeValidationReport Validation;
};

class FLUXPRIMEEDITOR_API FFluxPrimeAuthoringService
{
public:
	static FFluxPrimeAuthoringResult CreateDraft(const FFluxPrimeDraftRequest& Request);
	static FFluxPrimeAuthoringResult Register(const FFluxPrimeResolvedProfile& Context,
		UFluxPrimeBaseIdentity* Identity, int32 PoolCapacity);
};
