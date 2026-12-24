#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "GameplayTagContainer.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "Framework/Systems/FluxPrimeSnapshotSystem.h"

class UFluxPrimeAnimationData;
class UInstancedStaticMeshComponent;
class UWorld;
struct FFluxPrimeMeshOrientationConfig;

/**
 * Borrowed initialization inputs passed to generic and Tier-2 custom systems.
 *
 * Systems must resolve buffer IDs and copy any needed configuration during
 * InitializeSystem() rather than retaining references to this struct.
 */
struct FLUXPRIME_API FFluxPrimeSystemInitContext
{
	UWorld* World = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;
	const TArray<FFluxPrimeArchetypeEntityCatalog>* EntityCatalog = nullptr;
	TArray<TObjectPtr<UInstancedStaticMeshComponent>>* Components = nullptr;
	const TArray<TObjectPtr<UFluxPrimeAnimationData>>* ResolvedAnimationData = nullptr;
	FOnFluxPrimePayload* Outbound = nullptr;
	const FFluxPrimeMeshOrientationConfig* MeshOrientation = nullptr;
	TConstArrayView<FGameplayTag> GlobalStateTags;
	TConstArrayView<FGameplayTag> GlobalNotifyTags;
	bool bHasAuthority = false;
	bool bNetworked = false;
	bool bReplicatedPlayback = false;
	uint32 SessionSeed = 0;
	FFluxPrimeSystemFacts NotifyFacts;
};
