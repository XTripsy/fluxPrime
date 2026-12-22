#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "FluxPrimeCrowdsDeathEventChannel.generated.h"

class UWorld;

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsDeathEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Crowds|Death Event")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Crowds|Death Event")
	FName Identity = NAME_None;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnFluxPrimeCrowdDeathEventBP, const FFluxPrimeCrowdsDeathEvent&, Event);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnFluxPrimeCrowdDeathEventNative, const FFluxPrimeCrowdsDeathEvent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnFluxPrimeCrowdDeathBatchNative, TConstArrayView<FFluxPrimeCrowdsDeathEvent>);

UCLASS(BlueprintType)
class FLUXPRIMECROWDS_API UFluxPrimeCrowdsDeathEventChannel : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	bool HasAnyListeners() const;
	void BroadcastDeaths(const UWorld* SourceWorld, TConstArrayView<FFluxPrimeCrowdsDeathEvent> Events);

	/** Shared PIE assets deliver to Blueprint targets in the source world and to worldless targets.
	 * Check authority before gameplay work and unbind persistent listeners on EndPlay. */
	UPROPERTY(BlueprintAssignable, Transient, Category = "Crowds|Death Event")
	FOnFluxPrimeCrowdDeathEventBP OnEnemyDied;

	/** Shared asset bindings. Use the world subsystem for per-world native delivery. */
	FOnFluxPrimeCrowdDeathEventNative OnEnemyDiedNative;

	/** Shared asset binding. The batch view is valid for the duration of the callback. */
	FOnFluxPrimeCrowdDeathBatchNative OnEnemyDeathsBatchNative;

protected:
	virtual void PostInitProperties() override;
	virtual void PostLoad() override;
	virtual void BeginDestroy() override;

private:
	void RegisterWorldCleanup();
	void HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);

	FDelegateHandle WorldCleanupHandle;
};
