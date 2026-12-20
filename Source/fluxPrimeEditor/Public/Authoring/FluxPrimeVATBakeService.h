// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Materials/MaterialLayersFunctions.h"

class UFluxPrimeAnimationData;
class UMaterialInstanceConstant;
class UStaticMesh;

struct FLUXPRIMEEDITOR_API FFluxPrimeVATBakeOptions
{
	/** Loads defaults from UFluxPrimeEditorSettings. */
	static FFluxPrimeVATBakeOptions FromSettings();

	int32 LightmapUVIndex = 2;
	bool bGenerateLightmapUVs = true;
	/** When false, skips SetLightMapIndex (preserving mesh-wide LightMapCoordinateIndex on reduced LODs) and ensures UVChannel + 1 channels with bGenerateLightmapUVs = false. */
	bool bConfigureLightmapIndex = true;
	/**
	 * When true and DataAsset->LODSettings is empty while StaticMesh or SkeletalMesh has > 1 LOD,
	 * BuildAndBakeLODs auto-populates LODSettings from the mesh LODs before baking.
	 * Defaults to false so headless callers and tests never silently mutate DataAsset.
	 */
	bool bAutoPopulateLODSettingsFromMesh = false;
	EMaterialParameterAssociation ParameterAssociation = EMaterialParameterAssociation::LayerParameter;
	/** Optional override; when empty, reads DataAsset->TargetMaterialInstances. */
	TArray<TSoftObjectPtr<UMaterialInstanceConstant>> TargetMaterialOverrides;
};

struct FLUXPRIMEEDITOR_API FFluxPrimeVATBakeResult
{
	FString ToSummary() const;

	bool bSucceeded = false;
	int32 UpdatedMaterialCount = 0;
	TArray<FString> Errors;
	TArray<FString> Warnings;
	TArray<UObject*> DirtyAssets;
};

class FLUXPRIMEEDITOR_API FFluxPrimeVATBakeService
{
public:
	/** Pure read-only pre-bake validation; safe in headless -NullRHI without an editor world. */
	static FFluxPrimeVATBakeResult ValidateForBake(
		const UFluxPrimeAnimationData* DataAsset,
		const FFluxPrimeVATBakeOptions& Options,
		bool bRequireEditorWorld = false);

	/**
	 * Ensures UV channels exist for LightmapUVIndex (works around UE 5.6 SetLightMapIndex off-by-one).
	 * Returns number of UV channels added.
	 */
	static int32 EnsureUVChannelsForLightmap(UStaticMesh* StaticMesh, int32 LODIndex, int32 LightmapUVIndex);

	/**
	 * Executes the 3-step UE 5.6 AnimToTexture bake pipeline:
	 *   1. EnsureUVChannelsForLightmap + UAnimToTextureBPLibrary::SetLightMapIndex
	 *   2. UAnimToTextureBPLibrary::AnimationToTexture
	 *   3. SyncDataAnimationsFromClips + UAnimToTextureBPLibrary::UpdateMaterialInstanceFromDataAsset
	 * Marks DataAsset, baked textures, StaticMesh, and updated Material Instances dirty.
	 */
	static FFluxPrimeVATBakeResult BakeVAT(
		UFluxPrimeAnimationData* DataAsset,
		const FFluxPrimeVATBakeOptions& Options);
};
