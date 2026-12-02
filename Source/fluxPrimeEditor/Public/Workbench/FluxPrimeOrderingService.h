#pragma once

#include "CoreMinimal.h"
#include "Context/FluxPrimeConfigurationResolver.h"
#include "Validation/FluxPrimeValidationService.h"

class UFluxPrimeStateConfiguration;

/**
 * One proposed ordering. Order maps each new position to the original index,
 * so Apply permutes the live array only when Signature still matches.
 */
struct FLUXPRIMEEDITOR_API FFluxPrimeOrderPreview
{
	bool bSucceeded = false;
	FString Error;
	TWeakObjectPtr<UObject> SourceAsset;
	FString Signature;
	TArray<int32> Order;
	TArray<FString> Labels;
	FFluxPrimeValidationReport Server;
	FFluxPrimeValidationReport Client;
};

/**
 * Preview and apply ordering changes for systems, catalog entries, and transitions.
 *
 * Previews never mutate assets. Apply re-checks the preview signature and runs in
 * one transaction, so a stale or conflicting preview is rejected instead of applied.
 */
class FLUXPRIMEEDITOR_API FFluxPrimeOrderingService
{
public:
	static FFluxPrimeOrderPreview PreviewSystemOrder(const FFluxPrimeResolvedProfile& Context);
	static bool ApplySystemOrder(const FFluxPrimeResolvedProfile& Context,
		const FFluxPrimeOrderPreview& Preview, FString& OutError);

	static FFluxPrimeOrderPreview PreviewCatalogReorder(const FFluxPrimeResolvedProfile& Context,
		int32 FromIndex, int32 ToIndex);
	static bool ApplyCatalogReorder(const FFluxPrimeResolvedProfile& Context,
		const FFluxPrimeOrderPreview& Preview, FString& OutError);

	/** Moves one transition within a state entry. Rejects unsupported ability transitions and PIE. */
	static bool MoveTransition(UFluxPrimeStateConfiguration* StateIdentity, int32 StateIndex,
		int32 TransitionIndex, int32 Offset, FString& OutError);
};
