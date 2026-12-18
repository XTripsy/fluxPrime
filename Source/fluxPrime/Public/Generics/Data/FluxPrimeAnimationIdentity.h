// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AnimToTextureDataAsset.h"
#include "Containers/StaticArray.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "FluxPrimeAnimationIdentity.generated.h"

UCLASS(BlueprintType, Blueprintable)
class FLUXPRIME_API UFluxPrimeAnimationData : public UAnimToTextureDataAsset
{
	GENERATED_BODY()
	
public:
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;

	/** PostLoad materializes legacy clips once. An empty view always means missing clips. */
	static TConstArrayView<FFluxPrimeAnimationVariant> GetEffectiveVariants(const FFluxPrimeAnimationDefinition& Definition)
	{
		return Definition.Variants;
	}

#if WITH_EDITOR
	/** Refresh cached bake ranges without moving absolute notify frames. */
	UFUNCTION(CallInEditor, Category = "Animation")
	void RefreshAnimationBounds();
#endif

	UPROPERTY(EditAnywhere, Category = "Animation")
	TArray<FFluxPrimeAnimationDefinition> DataAnimations;
	
protected:
#if WITH_EDITOR
	virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	bool bNeedsVariantMigration = false;
};
