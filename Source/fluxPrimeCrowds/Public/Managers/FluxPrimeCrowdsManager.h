// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Data/FluxPrimeCrowdsDeathEventChannel.h"
#include "Event/FluxPrimeCrowdsEvent.h"
#include "Engine/StreamableManager.h"
#include "Components/ActorComponent.h"
#include "Framework/Core/FluxPrimeBaseManager.h"
#include "Modules/FluxPrimeCrowdsSystemsModule.h"
#include "Framework/Core/FluxPrimeDebugReadView.h"
#include "FluxPrimeCrowdsManager.generated.h"

class UNiagaraDataChannelAsset;
class UNiagaraSystem;
class UFluxPrimeCrowdsVFXSubsystem;
class UFluxPrimeCrowdsWorldSubsystem;
enum class EFluxPrimeSpawnVFXReason : uint8;

UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent), HideCategories=(Tags, Activation, Cooking, AssetUserData, Navigation))
class FLUXPRIMECROWDS_API UFluxPrimeCrowdsManager : public UFluxPrimeBaseManager
{
	GENERATED_BODY()

public:
	UFluxPrimeCrowdsManager();
	void PreLoading();
	void RequestAction(const FInstancedStruct& payload);
	void HandleDeathVFX(const FFluxPrimeCrowdsDeathVFXBatchPayload& Payload);

	UFUNCTION(BlueprintPure, Category = "Crowds|Death Event")
	UFluxPrimeCrowdsDeathEventChannel* GetDeathEventChannel() const;

	inline const TMap<FUniqueNetIdRepl, int32>& GetPlayerKillsData() const { return PlayerKillsData; }
	inline const TArray<TObjectPtr<UFluxPrimeCrowdsIdentity>>& GetResolvedCrowdIdentities() const { return ResolvedCrowdIdentities; }

#if !UE_BUILD_SHIPPING
	/** Read-only inspection view for the debug layer. Valid for the current pass only. */
	virtual TConstArrayView<FFluxPrimeDebugArchetypeMeta> GetDebugArchetypeMeta() override;
#endif

	/** Resolves a cached module index to the expected module type, or null when absent/mismatched. */
	template<typename T>
	T* FindModule(int32 cachedIndex) const
	{
		if (!ModuleFragments || !ModuleFragments->IsValidIndex(cachedIndex)) return nullptr;
		return (*ModuleFragments)[cachedIndex].GetMutablePtr<T>();
	}

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Crowds|Death Event")
	TObjectPtr<UFluxPrimeCrowdsDeathEventChannel> DeathEventChannel = nullptr;

	UPROPERTY(VisibleAnywhere, Category = "Crowds | Crowds Manager | Targets", meta = (AllowPrivateAccess = true))
	TArray<FFluxPrimeTargetCatalog> CrowdsTarget;

#if !UE_BUILD_SHIPPING
	TArray<FFluxPrimeDebugArchetypeMeta> DebugArchetypeMeta;
#endif

protected:
	/** Validates and resolves the catalog before any asset is loaded. Exposed for tests and subclasses. */
	bool ValidateAndResolveConfiguration();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Module configuration owned by the duplicated manager configuration. */
	TArray<FInstancedStruct>* ModuleFragments = nullptr;

private:
	UFUNCTION()
	void Initialize();
	
	void InitializedModules();
	void InitializeComponentCrowds();
	UFUNCTION(BlueprintCallable)
	void InitializedPlayer();
	
	inline void RegisterNotifyID(FGameplayTag identity)
	{
		if (GetNotifyID(identity) != INDEX_NONE) return;

		NotifyID.Add(identity);
	}
	
	inline int32 GetNotifyID(FGameplayTag identity) const
	{
		int32 index = 0;
		for (const auto& pair : NotifyID)
		{
			if (pair == identity) return index;
			index++;
		}

		return INDEX_NONE;
	}
	/** Registers the inbound payload types this manager owns with the base routing table. */
	void RegisterNetworkHandlers();

	void HandleSpawnAction(const FInstancedStruct& payload);
	UFluxPrimeCrowdsVFXSubsystem* GetSpawnVFXSubsystem(EFluxPrimeSpawnVFXReason& OutReason) const;
	void LogSpawnVFXSkip(FName Context, EFluxPrimeSpawnVFXReason Reason);
	void HandleSnapshotPayload(const FInstancedStruct& payload);
	void HandleKillAction(const FInstancedStruct& payload);
	void EnqueueDeathEvent(const FVector& Location, FName Identity);
	void FlushPendingDeathEvents(const UWorld* World);
	void ClearPendingDeathEvents();
	void HandleHitCosmetic(const FInstancedStruct& Payload);
	void ConfigureCombatCosmetics();
	void StageHitCosmetic(int32 Archetype, int32 Row, const FVector& Position, const FVector& Delta, double ImpulseSpeed);
	void CaptureDeathVFX(int32 Archetype, int32 Row, const FVector& Location);
	void OnCosmeticRowRemoved(int32 Archetype, int32 RemovedRow, int32 TailRow);
	void ResetSpawnPresentation(int32 Archetype, int32 Row);
	bool IsCosmeticInView(const FVector& Position) const;
	bool CanWriteReaction() const;
	void FlushOutboundCosmetics();
	bool TakeNextDeathBatch(int32& Offset, FFluxPrimeCrowdsDeathVFXBatchPayload& Batch);
	void ClearPendingCosmetics();
	void ResetReactionCustomData(int32 Archetype, int32 Row);
	void WriteReactionCustomData(int32 Archetype, int32 Row, float StartTime, float Angle);
	void MarkCustomDataDirty(int32 Archetype);
	int32 FlushPendingCustomDataDirty();

	friend class UFluxPrimeCrowdsWorldSubsystem;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FFluxPrimeCrowdsDeathEventsTest;
	friend class FFluxPrimeHitVFXTriggerPolicyTest;
	friend class FFluxPrimeHitVFXAssetRedirectTest;
	friend class FFluxPrimeCrowdsCosmeticClientTest;
	friend class FFluxPrimeCrowdsCosmeticAuthorityTest;
	friend class FFluxPrimeCrowdsCosmeticNDCTest;
	friend class FFluxPrimeCrowdsSpawnVFXActivationTest;
#endif

	UPROPERTY(EditAnywhere, Category = "Crowds | Spawn VFX")
	TObjectPtr<UNiagaraSystem> SpawnVFXSystem = nullptr;

	UPROPERTY(EditAnywhere, Category = "Crowds | Spawn VFX")
	TObjectPtr<UNiagaraDataChannelAsset> SpawnVFXDataChannel = nullptr;

	UPROPERTY(EditAnywhere, Category = "Crowds | Spawn VFX", meta = (Units = "cm"))
	float SpawnVFXHeightOffset = 0.0f;

	/** Maximum spawn effects per world tick. Zero allows any number of records. */
	UPROPERTY(EditAnywhere, Category = "Crowds | Spawn VFX", meta = (ClampMin = "0"))
	int32 MaxSpawnVFXPerTick = 256;
	TMap<FName, uint64> SpawnVFXLoggedSkips;

	UPROPERTY(EditAnywhere, Category = "Crowds | Hit VFX")
	TObjectPtr<UNiagaraSystem> HitVFXSystem = nullptr;

	UPROPERTY(EditAnywhere, Category = "Crowds | Hit VFX")
	TObjectPtr<UNiagaraDataChannelAsset> HitVFXDataChannel = nullptr;

	UPROPERTY(EditAnywhere, Category = "Crowds | Hit VFX", meta = (Units = "cm"))
	float HitVFXHeightOffset = 80.0f;

	UPROPERTY(EditAnywhere, Category = "Crowds | Combat Cosmetics", meta = (Units = "cm"))
	float CosmeticVFXMaxClientDistance = 8000.0f;

	UPROPERTY(EditAnywhere, Category = "Crowds | Combat Cosmetics", meta = (Units = "cm", ClampMin = "1"))
	float ReactionMatchMaxDistanceCm = 150.0f;

	UPROPERTY(EditAnywhere, Category = "Crowds | Combat Cosmetics", meta = (Units = "cm", ClampMin = "0"))
	float ReactionAmbiguityMarginCm = 25.0f;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> DeathVFXSystem = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraDataChannelAsset> DeathVFXDataChannel = nullptr;

	FName DeathVFXPositionVariable = TEXT("Position");
	float DeathVFXHeightOffset = 0.f;
	float HitVFXMaxImpulseSpeed = MAX_uint16;
	FInstancedStruct OutboundHitCosmetics;
	TMap<uint32, int32> OutboundHitRows;
	TArray<FFluxPrimeCrowdsDeathVFXRecord> OutboundDeathVFX;
	TArray<TBitArray<>> DeathEmittedRows;
	TOptional<uint16> LastHitCosmeticSequence;
	TOptional<uint16> LastDeathVFXSequence;
	uint16 NextDeathVFXSequence = 0;
	bool bCosmeticsShuttingDown = false;

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> CrowdsComponents;
	TBitArray<> PendingCustomDataDirtyArchetypes;
#if WITH_DEV_AUTOMATION_TESTS
	// NullRHI tests can exercise CPU-side writes without a render scene.
	TOptional<bool> ReactionRenderingOverride;
#endif

	TMap<FName, TSoftObjectPtr<UStaticMesh>> CrowdsMeshSoftRef;
	TMap<FName, TSoftObjectPtr<UFluxPrimeAnimationData>> CrowdsAnimationSoftRef;
	TSharedPtr<FStreamableHandle> StreamingHandle;

	UPROPERTY(VisibleAnywhere)
	TMap<FUniqueNetIdRepl, int32> PlayerKillsData;
	TMap<FName, int8> CrowdsTypes;
	TArray<FGameplayTag> NotifyID;

	/** Catalog entries resolved once at initialization. Archetype indices are positional. */
	UPROPERTY()
	TArray<TObjectPtr<UFluxPrimeCrowdsIdentity>> ResolvedCrowdIdentities;

	/** One validated animation asset per archetype, in the same order as the catalog. */
	UPROPERTY()
	TArray<TObjectPtr<UFluxPrimeAnimationData>> ResolvedAnimationData;

	int16 CrowdsSpawnerModuleIndex = INDEX_NONE, CrowdsSystemModuleIndex = INDEX_NONE, CrowdsDataModuleIndex = INDEX_NONE;

	/** True only when every module that was present initialized successfully; gates TickComponent. */
	bool bModulesInitialized = false;
	TArray<FFluxPrimeCrowdsDeathEvent> PendingDeathEvents;
	bool bFlushingDeathEvents = false;
	bool bDeathEventsShuttingDown = false;
};
