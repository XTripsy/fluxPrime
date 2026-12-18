#pragma once

#include "CoreMinimal.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "FluxPrimeIdentityData.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeArchetypeEntityCatalog
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	TObjectPtr<UFluxPrimeBaseEntityConfiguration> EntityIdentity;
	
	UPROPERTY(EditAnywhere)
	TObjectPtr<UFluxPrimeDataStoreConfiguration> DataStoreIdentity;
	
	UPROPERTY(EditAnywhere, meta = (ClampMin = "1"))
	int32 TotalEntityOnPool = 0;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeEntityLookup
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	int32 EntityID = 0;
	
	UPROPERTY(EditAnywhere)
	int8 EntityType = 0;
	
	bool operator==(const FFluxPrimeEntityLookup& Other) const
	{
		return EntityID == Other.EntityID && EntityType == Other.EntityType;
	}
};