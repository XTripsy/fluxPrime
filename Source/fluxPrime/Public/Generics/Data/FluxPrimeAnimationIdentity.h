// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AnimToTextureDataAsset.h"
#include "Containers/StaticArray.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "FluxPrimeAnimationIdentity.generated.h"

#if WITH_EDITORONLY_DATA
class UMaterialInstanceConstant;
#endif

UCLASS(BlueprintType, Blueprintable)
class FLUXPRIME_API UFluxPrimeAnimationData : public UAnimToTextureDataAsset
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	/**
	 * Re-syncs DataAnimations[i].AnimationStartFrame/EndFrame from baked Animations[AnimationIndex].
	 * Shared by PostEditChangeProperty and FFluxPrimeVATBakeService.
	 * Optionally records DataAnimations indices whose AnimationIndex falls outside Animations.
	 */
	void SyncDataAnimationsFromClips(TArray<int32>* OutOutOfRangeEntries = nullptr);
#endif

	UPROPERTY(EditAnywhere, Category = "Animation")
	TArray<FFluxPrimeAnimationDefinition> DataAnimations;

#if WITH_EDITORONLY_DATA
	/**
	 * Target Material Instance(s) updated by FFluxPrimeVATBakeService.
	 * Array supports single-LOD (1 entry), shared-variant MIs, and future multi-LOD mapping.
	 * Stripped completely from cooked/Shipping builds.
	 */
	UPROPERTY(EditAnywhere, Category = "Material")
	TArray<TSoftObjectPtr<UMaterialInstanceConstant>> TargetMaterialInstances;
#endif

protected:
#if WITH_EDITOR
	virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
};
