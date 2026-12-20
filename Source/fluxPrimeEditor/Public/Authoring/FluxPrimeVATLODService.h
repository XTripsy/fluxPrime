// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Authoring/FluxPrimeVATBakeService.h"

class UFluxPrimeAnimationData;
class UMaterialInstanceConstant;
class UMaterialInterface;
class USkeletalMesh;
class UStaticMesh;
class UTexture2D;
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

struct FLUXPRIMEEDITOR_API FFluxPrimeVATLODProvisionRequest
{
	UFluxPrimeAnimationData* DataAsset = nullptr;
	/** Optional StaticMesh whose Material Slots and SectionInfoMap are wired to the provisioned LOD MIs. */
	UStaticMesh* StaticMesh = nullptr;
	/** Optional parent material for newly created animated LOD 1..N MIs (defaults to LOD0 MI's parent). */
	UMaterialInterface* AnimatedLODBaseMaterialOverride = nullptr;
	/** Optional parent material for the farthest non-WPO LOD MI (defaults to DataAsset/Project Settings resolution). */
	UMaterialInterface* StaticLODBaseMaterialOverride = nullptr;
	/** Optional albedo texture applied to LOD 0 MI (via DefaultVATAlbedoParameterName) and propagated to newly created LOD MIs. */
	UTexture2D* DefaultAlbedoTexture = nullptr;
	/** When true and StaticMesh is valid, updates Material Slots and SectionInfoMap for LOD 0..N-1. */
	bool bBindStaticMeshSlots = true;
};

struct FLUXPRIMEEDITOR_API FFluxPrimeVATLODProvisionResult
{
	bool bSucceeded = false;
	FString Error;
	TArray<FString> Warnings;
	TArray<UTexture2D*> ResolvedWeightTextures;
	TArray<UMaterialInstanceConstant*> ResolvedMaterialInstances;
	TArray<FName> SlotNames;
	TArray<UMaterialInterface*> SlotMaterials;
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
	 * Shared per-LOD VAT asset provisioner used by both CreateDraft and BuildAndBakeLODs.
	 * Reuses LOD 0 BoneWeightTexture & TargetMaterialInstances[0] verbatim, provisions or idempotently reuses
	 * VAT/LOD1..N/ assets (skipping BoneWeight for bLastLODDisableWPO), applies optional DefaultAlbedoTexture,
	 * propagates matching global parameters onto newly created LOD MIs, and optionally binds StaticMesh slots/sections.
	 */
	static FFluxPrimeVATLODProvisionResult ProvisionVATLODAssets(
		const FFluxPrimeVATLODProvisionRequest& Request,
		TArray<UObject*>& InOutCreatedAssets);

	/**
	 * Pure read-only validation before mirroring a SkeletalMesh to a StaticMesh; safe in headless -NullRHI.
	 * Clamps LOD count to [1..Min(MaxLODs, MAX_STATIC_MESH_LODS)] and rejects NumSections > 1 on ANY mirrored LOD
	 * before creating any package.
	 */
	static bool ValidateSkeletalMeshForMirroring(
		const USkeletalMesh* SkeletalMesh,
		int32 MaxLODs,
		int32& OutMirroredLODCount,
		TArray<FString>& OutWarnings,
		FString& OutError);

	/**
	 * Extracts strictly decreasing ScreenSize thresholds for LOD 0..LODCount-1 from a SkeletalMesh;
	 * pure read-only and safe in headless -NullRHI.
	 */
	static bool ExtractSkeletalMeshLODScreenSizes(
		const USkeletalMesh* SkeletalMesh,
		int32 LODCount,
		TArray<float>& OutScreenSizes);

	/**
	 * Mirrors SkeletalMesh LOD 0..N-1 (or LOD 0 only when !bMirrorAllLODs) into a single UStaticMesh asset
	 * with compacted FMeshDescriptions, bGenerateLightmapUVs = false on LOD 1..N, bAutoComputeLODScreenSize = 0,
	 * copied monotonic ScreenSizes, and locked reduction settings (PercentTriangles = 1.0f, BaseLODModel = n).
	 * Rejects NumSections > 1 on any mirrored LOD BEFORE creating the destination package.
	 */
	static UStaticMesh* MirrorSkeletalMeshToStaticMesh(
		USkeletalMesh* SkeletalMesh,
		const FString& PackagePath,
		const FString& MeshAssetName,
		bool bMirrorAllLODs,
		int32 UVChannel,
		bool bLastLODDisableWPO,
		bool bGenerateLOD0LightmapUVs,
		int32 LightmapUVIndex,
		TArray<UObject*>& InOutCreatedAssets,
		TArray<float>& OutScreenSizes,
		TArray<FString>& OutWarnings,
		FString& OutError);

	/**
	 * Executes the full end-to-end Build & Bake VAT LODs pipeline.
	 * When DataAsset->LODSettings is empty, delegates cleanly to single-LOD FFluxPrimeVATBakeService::BakeVAT.
	 */
	static FFluxPrimeVATLODResult BuildAndBakeLODs(
		UFluxPrimeAnimationData* DataAsset,
		const FFluxPrimeVATBakeOptions& Options);
};
