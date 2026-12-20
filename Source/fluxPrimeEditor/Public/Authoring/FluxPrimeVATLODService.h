// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Authoring/FluxPrimeVATBakeService.h"

class UFluxPrimeAnimationData;
class UMaterialInstanceConstant;
class UMaterialInterface;
class UStaticMesh;
struct FMeshDescription;
struct FMeshReductionSettings;
struct FOverlappingCorners;

struct FLUXPRIMEEDITOR_API FFluxPrimeVATLODMeshInspection
{
	int32 StaticMeshLODCount = 0;
	int32 SkeletalMeshLODCount = 0;
	bool bHasMultiLODSource = false;
	bool bStaticSkeletalLODCountMismatch = false;
	bool bStaticSingleWhileSkeletalMulti = false;
};

struct FLUXPRIMEEDITOR_API FFluxPrimeVATLODResult
{
	FString ToSummary() const;

	bool bSucceeded = false;
	bool bUsedSingleLODFallback = false;
	int32 BuiltLODCount = 0;
	int32 BakedVATLODCount = 0;
	int32 UpdatedMaterialCount = 0;
	TArray<FString> Errors;
	TArray<FString> Warnings;
	TArray<UObject*> CreatedAssets;
	TArray<UObject*> DirtyAssets;
	TArray<FString> RemainingPaths;
};

/**
 * Domain-agnostic multi-LOD Bone-mode VAT build & bake orchestrator.
 * Automates StaticMesh LOD reduction/materialization, VAT/LOD<n>/ asset provisioning,
 * Material Slot & SectionInfoMap wiring, isolated transient per-LOD baking, and
 * optional non-WPO farthest-LOD material seeding.
 */
class FLUXPRIMEEDITOR_API FFluxPrimeVATLODService
{
public:
	/** Inspects StaticMesh and SkeletalMesh LOD counts without mutating any asset; safe in headless -NullRHI. */
	static FFluxPrimeVATLODMeshInspection InspectMeshLODCounts(const UFluxPrimeAnimationData* DataAsset);

	/**
	 * Populates DataAsset->LODSettings[0..N-1] with PercentTriangles = 1.0f and strictly decreasing ScreenSize
	 * thresholds from StaticMesh (or SkeletalMesh if StaticMesh has <= 1 LOD, clamped to MAX_STATIC_MESH_LODS).
	 * Marks DataAsset dirty on success.
	 */
	static bool PopulateLODSettingsFromMesh(
		UFluxPrimeAnimationData* DataAsset,
		TArray<FString>& OutWarnings,
		FString& OutError);

	/** Pure read-only pre-flight validation; safe in headless -NullRHI without an editor world. */
	static FFluxPrimeVATLODResult ValidateForMultiLODBake(
		const UFluxPrimeAnimationData* DataAsset,
		const FFluxPrimeVATBakeOptions& Options,
		bool bRequireEditorWorld = false);

	/**
	 * Reduces BaseMeshDescription via IMeshReduction, compacts element IDs so VertexID values are
	 * contiguous 0..NumVertices-1, and ensures at least MinUVChannels UV channels exist.
	 */
	static bool ReduceStaticMeshLODFromBase(
		const FMeshDescription& BaseMeshDescription,
		const FOverlappingCorners& BaseOverlappingCorners,
		const FMeshReductionSettings& ReductionSettings,
		int32 MinUVChannels,
		FMeshDescription& OutReducedMeshDescription,
		float& OutMaxDeviation,
		FString& OutError);

	/**
	 * Idempotently updates/adds named Material Slots on StaticMesh and explicitly binds every LOD's
	 * sections in SectionInfoMap while preserving per-section rendering flags (and leaving OriginalSectionInfoMap intact).
	 */
	static bool EnsureStaticMeshMaterialSlotsAndBindSections(
		UStaticMesh* StaticMesh,
		TConstArrayView<FName> SlotNames,
		TConstArrayView<UMaterialInterface*> SlotMaterials,
		int32 LODCount,
		FString& OutError);

	/**
	 * Copies matching non-VAT GlobalParameter texture, scalar, and vector overrides from SourceMI onto DestMI.
	 * Intended for first-time creation of derived LOD Material Instances (including non-WPO far LODs).
	 * Returns the number of parameters copied.
	 */
	static int32 CopyGlobalMaterialParameters(
		const UMaterialInstanceConstant* SourceMI,
		UMaterialInstanceConstant* DestMI);

	/**
	 * Executes the full end-to-end Build & Bake VAT LODs pipeline.
	 * When DataAsset->LODSettings is empty, delegates cleanly to single-LOD FFluxPrimeVATBakeService::BakeVAT.
	 */
	static FFluxPrimeVATLODResult BuildAndBakeLODs(
		UFluxPrimeAnimationData* DataAsset,
		const FFluxPrimeVATBakeOptions& Options);
};
