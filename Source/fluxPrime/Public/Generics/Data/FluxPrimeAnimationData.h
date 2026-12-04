#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "FluxPrimeAnimationData.generated.h"

using FGetNotifyID = TFunction<int32(FGameplayTag)>;

namespace FluxAnimationConfig
{
	constexpr int8 AnimationArrayCount = 8;
}

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxCrowdsAnimationNotify
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	FGameplayTag AnimationNotifyTag;
	
	UPROPERTY(EditAnywhere)
	int32 AnimationNotifyFrame = 0;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxCrowdsRuntimeAnimationNotify
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	int32 AnimationNotifyID;
	
	UPROPERTY(EditAnywhere)
	int32 AnimationNotifyFrame = 0;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeRuntimeAnimationNotifyData
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	FFluxCrowdsRuntimeAnimationNotify AnimationNotify[FluxAnimationConfig::AnimationArrayCount];
	
	UPROPERTY()
	int8 AnimationNotifyCount;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeRuntimeAnimationNotify
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	TArray<FFluxPrimeRuntimeAnimationNotifyData> RuntimeAnimationNotifyData;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeRuntimeAnimationMapping
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	TArray<uint32> AnimationStart;
	
	UPROPERTY(EditAnywhere)
	TArray<uint32> AnimationEnd;
	
	UPROPERTY(EditAnywhere)
	TArray<bool> AnimationForceNotify;
	
	/** False for global state ids this archetype does not author; those entries are holes, not 0-frame clips. */
	UPROPERTY(EditAnywhere)
	TArray<bool> AnimationStateValid;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeCrowdsAnimationMapping
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	FFluxCrowdsAnimationNotify AnimationNotify[FluxAnimationConfig::AnimationArrayCount];
	
	UPROPERTY(EditAnywhere)
	uint32 AnimationStart;
	
	UPROPERTY(EditAnywhere)
	uint32 AnimationEnd;
	
	UPROPERTY(EditAnywhere)
	bool AnimationLoop;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAnimationDefinition
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	FGameplayTag StateTag;
	
	UPROPERTY(EditAnywhere)
	int8 AnimationIndex;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	int32 AnimationStartFrame;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	int32 AnimationEndFrame;
	
	UPROPERTY(EditAnywhere)
	bool AnimationForceNotify = false;
	
	UPROPERTY(EditAnywhere)
	FFluxCrowdsAnimationNotify AnimationNotifies[FluxAnimationConfig::AnimationArrayCount];
};