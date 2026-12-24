// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AnimToTextureDataAsset.h"
#include "Containers/StaticArray.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "FluxPrimeAnimationIdentity.generated.h"

#if WITH_EDITORONLY_DATA
class UMaterialInstanceConstant;
class UMaterialInterface;
class UTexture2D;
#endif

/**
 * Editor-only configuration for one StaticMesh LOD entry (index 0..N)
 * built and baked by FFluxPrimeVATLODService.
 * Properties are stripped from cooked/Shipping builds; struct declaration stays outside
 * WITH_EDITORONLY_DATA so UE 5.6 UHT generates valid reflection code for Shipping targets.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeVATLODSettings
{
	GENERATED_BODY()

#if WITH_EDITORONLY_DATA
	/** Target triangle ratio relative to LOD 0 (1.0 preserves full LOD 0 geometry or custom pre-imported LOD geometry). */
	UPROPERTY(EditAnywhere, Category = "VAT|LOD", meta = (ClampMin = "0.01", ClampMax = "1.0", UIMin = "0.01", UIMax = "1.0"))
	float PercentTriangles = 1.0f;

	/** Manual LOD switch screen size (projected bounding sphere diameter; strictly decreasing from LOD 0 to LOD N). */
	UPROPERTY(EditAnywhere, Category = "VAT|LOD", meta = (ClampMin = "0.0", ClampMax = "10.0", UIMin = "0.0", UIMax = "2.0"))
	float ScreenSize = 1.0f;

	/** Optional per-LOD override for NumDriverTriangles (0 = inherit asset NumDriverTriangles). */
	UPROPERTY(EditAnywhere, AdvancedDisplay, Category = "VAT|LOD", meta = (ClampMin = "0"))
	int32 NumDriverTrianglesOverride = 0;

	/** Optional per-LOD override for Sigma IDW exponent (<= 0 = inherit asset Sigma). */
	UPROPERTY(EditAnywhere, AdvancedDisplay, Category = "VAT|LOD", meta = (ClampMin = "0.0"))
	float SigmaOverride = 0.0f;

	/**
	 * Auto-populated per-LOD BoneWeight texture for LOD 1..N (unused on LOD 0, which uses BoneWeightTexture,
	 * and unused on the final LOD when bLastLODDisableWPO is enabled).
	 */
	UPROPERTY(EditAnywhere, AdvancedDisplay, Category = "VAT|LOD")
	TSoftObjectPtr<UTexture2D> BoneWeightTexture;

	/**
	 * Auto-populated per-LOD Material Instance for LOD 1..N (unused on LOD 0, which uses TargetMaterialInstances[0]).
	 * Reused idempotently on re-bake and safe across Content Browser renames/moves.
	 */
	UPROPERTY(EditAnywhere, AdvancedDisplay, Category = "VAT|LOD")
	TSoftObjectPtr<UMaterialInstanceConstant> MaterialInstance;
#endif
};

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

	/**
	 * Re-syncs DataAnimations[i] legacy scalar bounds and Variants[j] bounds from baked Animations[AnimationIndex].
	 * Shared by PostEditChangeProperty, RefreshAnimationBounds, FFluxPrimeVATBakeService, and FFluxPrimeVATLODService.
	 * Retains cached bounds on invalid bake/index and optionally records deduplicated DataAnimations indices in OutOutOfRangeEntries.
	 */
	void SyncDataAnimationsFromClips(TArray<int32>* OutOutOfRangeEntries = nullptr);
#endif

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	TArray<FFluxPrimeAnimationDefinition> DataAnimations;

#if WITH_EDITORONLY_DATA
	/**
	 * Target Material Instance(s) updated by FFluxPrimeVATBakeService.
	 * Array supports single-LOD (1 entry), shared-variant MIs, and LOD 0 binding during multi-LOD bakes.
	 * Stripped completely from cooked/Shipping builds.
	 */
	UPROPERTY(EditAnywhere, Category = "Material")
	TArray<TSoftObjectPtr<UMaterialInstanceConstant>> TargetMaterialInstances;

	/**
	 * Ordered StaticMesh LOD chain configuration (index 0 = LOD 0 .. index N = farthest LOD).
	 * When empty, Build & Bake VAT LODs falls back cleanly to single-LOD BakeVAT.
	 * Note: The current automation version only supports 1 material per model (LOD 0 NumSections == 1).
	 * Stripped completely from cooked/Shipping builds.
	 */
	UPROPERTY(EditAnywhere, Category = "VAT|LOD", meta = (ToolTip = "Ordered StaticMesh LOD chain (LOD 0..N). When empty, Build & Bake VAT LODs falls back to single-LOD Bake VAT. Note: the current automation version only supports 1 material per model."))
	TArray<FFluxPrimeVATLODSettings> LODSettings;

	/** When true, skips BoneWeight generation and VAT baking for the last LOD and assigns a non-WPO material instance. */
	UPROPERTY(EditAnywhere, Category = "VAT|LOD")
	bool bLastLODDisableWPO = false;

	/**
	 * Optional parent material for the last-LOD non-WPO Material Instance (no ML_BoneAnimation_CustomDataBlend layer).
	 * Falls back to UFluxPrimeEditorSettings::DefaultStaticLODBaseMaterial when unset.
	 */
	UPROPERTY(EditAnywhere, Category = "VAT|LOD", meta = (EditCondition = "bLastLODDisableWPO"))
	TSoftObjectPtr<UMaterialInterface> StaticLODBaseMaterial;
#endif

protected:
#if WITH_EDITOR
	virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	bool bNeedsVariantMigration = false;
};
