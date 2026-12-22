#pragma once

#include "Data/FluxPrimeCrowdsDeathEventChannel.h"
#include "FluxPrimeCrowdsDeathEventTestReceiver.generated.h"

UCLASS()
class UFluxPrimeCrowdsDeathEventTestReceiver : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void ReceiveDeath(const FFluxPrimeCrowdsDeathEvent& Event)
	{
		Events.Add(Event);
	}

	void ReceiveBatch(TConstArrayView<FFluxPrimeCrowdsDeathEvent> Batch)
	{
		Events.Append(Batch.GetData(), Batch.Num());
	}

	TArray<FFluxPrimeCrowdsDeathEvent> Events;
};
