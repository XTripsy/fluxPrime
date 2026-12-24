// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "FluxPrimePreviewLibrary.generated.h"

class UFluxPrimeAnimationData;
class UFluxPrimeBaseEntityConfiguration;
class UInstancedStaticMeshComponent;
class UStaticMesh;

/**
 * Domain-agnostic, runtime-safe Blueprint helpers for previewing any UFluxPrimeBaseEntityConfiguration
 * asset (Construction Script, CallInEditor, or PIE) without C++ or domain casts.
 * All functions are strictly read-only toward DataAssets and null/bounds-safe.
 */
UCLASS()
class FLUXPRIME_API UFluxPrimePreviewLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Safely resolves and loads the preview StaticMesh from any entity configuration via its reference slots. */
	UFUNCTION(BlueprintPure, Category = "FluxPrime|Preview", meta = (ToolTip = "Safely resolves and loads the StaticMesh referenced by an entity configuration without requiring domain casts."))
	static UStaticMesh* GetPreviewMesh(const UFluxPrimeBaseEntityConfiguration* Config);

	/** Safely resolves and loads the UFluxPrimeAnimationData from any entity configuration via its reference slots. */
	UFUNCTION(BlueprintPure, Category = "FluxPrime|Preview", meta = (ToolTip = "Safely resolves and loads the UFluxPrimeAnimationData referenced by an entity configuration without requiring domain casts."))
	static UFluxPrimeAnimationData* GetPreviewAnimationData(const UFluxPrimeBaseEntityConfiguration* Config);

	/** Looks up [StartFrame, EndFrame] for a state tag in AnimationData. Returns false safely if null or absent. */
	UFUNCTION(BlueprintPure, Category = "FluxPrime|Preview", meta = (DisplayName = "Get Preview Animation Frame Range By State", ToolTip = "Looks up the baked VAT StartFrame and EndFrame for the given StateTag. Returns false safely on null or missing entries."))
	static bool GetPreviewAnimationFrameRangeByState(
		const UFluxPrimeAnimationData* AnimationData,
		FGameplayTag StateTag,
		float& OutStartFrame,
		float& OutEndFrame);

	/** Looks up [StartFrame, EndFrame] and StateTag by DataAnimations index. Returns false safely if null or out of bounds. */
	UFUNCTION(BlueprintPure, Category = "FluxPrime|Preview", meta = (DisplayName = "Get Preview Animation Frame Range By Index", ToolTip = "Looks up the baked VAT StartFrame, EndFrame, and StateTag by DataAnimations index. Returns false safely when null or out of range."))
	static bool GetPreviewAnimationFrameRangeByIndex(
		const UFluxPrimeAnimationData* AnimationData,
		int32 AnimationIndex,
		float& OutStartFrame,
		float& OutEndFrame,
		FGameplayTag& OutStateTag);

	/**
	 * Writes VAT custom data indices 0..5 matching FFluxPrimeAnimationSystem order:
	 * [0]=PreviousStartTime, [1]=PreviousStartFrame, [2]=PreviousEndFrame,
	 * [3]=RealTime, [4]=StartFrame, [5]=EndFrame.
	 */
	UFUNCTION(BlueprintCallable, Category = "FluxPrime|Preview", meta = (ToolTip = "Writes the 6 VAT animation custom-data floats (indices 0..5) to an InstancedStaticMeshComponent in exact FFluxPrimeAnimationSystem order. Safely returns false if ISMC is invalid, InstanceIndex is out of range, or NumCustomDataFloats < 6."))
	static bool ApplyPreviewAnimationCustomData(
		UInstancedStaticMeshComponent* ISMC,
		int32 InstanceIndex,
		float StartFrame,
		float EndFrame,
		float RealTime,
		float PreviousStartTime = 0.0f,
		float PreviousStartFrame = -1.0f,
		float PreviousEndFrame = -1.0f,
		bool bMarkRenderStateDirty = true);

	/** Convenience wrapper that resolves a state's frame range from AnimationData and writes VAT custom data 0..5. */
	UFUNCTION(BlueprintCallable, Category = "FluxPrime|Preview", meta = (ToolTip = "Resolves StateTag in AnimationData and writes VAT custom data indices 0..5 to ISMC. Returns false safely if any input is invalid or the state is not found."))
	static bool ApplyPreviewStateCustomData(
		UInstancedStaticMeshComponent* ISMC,
		int32 InstanceIndex,
		const UFluxPrimeAnimationData* AnimationData,
		FGameplayTag StateTag,
		float RealTime,
		float PreviousStartTime = 0.0f,
		float PreviousStartFrame = -1.0f,
		float PreviousEndFrame = -1.0f,
		bool bMarkRenderStateDirty = true);
};
