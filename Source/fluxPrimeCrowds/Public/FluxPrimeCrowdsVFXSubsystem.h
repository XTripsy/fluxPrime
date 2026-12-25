#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "FluxPrimeCrowdsVFXSubsystem.generated.h"

class UNiagaraSystem;
class UNiagaraComponent;
class UNiagaraDataChannelAsset;

enum class EFluxPrimeSpawnVFXReason : uint8
{
	None, ModulesNotInitialized, CosmeticShutdown, NoWorld, TearingDown, DedicatedServer, CannotRender,
	WorldPaused, SystemNull, ChannelNull, SubsystemMissing, ListenServerReceive, NonFinitePosition,
	InvalidSchema, ListenerMissing, ListenerKindMismatch, ListenerSystemMismatch, ListenerPositionMismatch,
	ListenerPaused, ListenerUnregistered, ComponentRegistrationFailed, ActivationInactive, OverBudget,
	GetDataChannelFailed, GetDataChannelInstanceFailed, WriterAcquisitionFailed, PositionWriterFailed,
	InjectedWriterFailure, Count
};

const TCHAR* LexToString(EFluxPrimeSpawnVFXReason Reason);

struct FFluxPrimeCrowdsHitVFXRecord
{
	FVector Position;
	FVector Direction;
	/** Applied planar speed change in cm/s, capped by the authored MaxKnockbackSpeed. */
	double ImpulseSpeed;
};

enum class EFluxPrimeCrowdsAbilityVFX : uint8
{
	None,
	MeleeExecution,
	ProjectileImpact
};

enum class EFluxPrimeCrowdsProjectileHitType : int32
{
	Pawn = 0,
	Ground = 1,
	OtherBlocking = 2,
	Expiry = 3
};

struct FFluxPrimeCrowdsAbilityVFXRecord
{
	FVector Position;
	/** Travel direction for melee, surface normal for projectile impacts. */
	FVector Axis;
	EFluxPrimeCrowdsProjectileHitType HitType = EFluxPrimeCrowdsProjectileHitType::OtherBlocking;
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsVFXListener
{
	GENERATED_BODY()

	void ResetPendingSpawnVFX()
	{
		PendingSpawnPositions.Reset();
		DroppedSpawnPositions = 0;
	}

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraDataChannelAsset> Channel = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Component = nullptr;
	UPROPERTY(Transient)
	FName PositionVariable;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> AbilitySystem = nullptr;
	EFluxPrimeCrowdsAbilityVFX AbilityVFXKind = EFluxPrimeCrowdsAbilityVFX::None;
	uint64 AbilityListenerId = 0;
	int32 MaxAbilityRecordsPerTick = 0;
	TArray<FFluxPrimeCrowdsAbilityVFXRecord> PendingAbilityVFX;
	bool bHitVFXChannel = false;
	bool bSpawnChannel = false;
	TArray<FFluxPrimeCrowdsHitVFXRecord> PendingHitVFX;
	TArray<FVector> PendingDeathPositions;
	TArray<FVector> PendingSpawnPositions;
	uint64 DroppedSpawnPositions = 0;
};

/** Owns one persistent cosmetic listener per Global channel. */
UCLASS()
class FLUXPRIMECROWDS_API UFluxPrimeCrowdsVFXSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static bool IsConfigurationValid(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel, FName PositionVariable);
	bool PreWarmListener(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel, FName PositionVariable);
	bool Publish(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel, FName PositionVariable, const FVector& Position);
	bool PreWarmSpawnListener(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel,
		EFluxPrimeSpawnVFXReason* OutReason = nullptr);
	bool QueueSpawnVFX(const UNiagaraSystem* System, const UNiagaraDataChannelAsset* Channel,
		const FVector& Position, int32 MaxRecordsPerTick, EFluxPrimeSpawnVFXReason* OutReason = nullptr);
	void LogSpawnVFXRejection(const TCHAR* Stage, EFluxPrimeSpawnVFXReason Reason,
		const UNiagaraDataChannelAsset* Channel, const UNiagaraSystem* System, const TCHAR* Detail = TEXT(""));
	void DiscardPendingSpawnVFX(const UNiagaraDataChannelAsset* Channel);
	bool PreWarmHitVFXListener(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel);
	bool QueueHitVFX(const UNiagaraDataChannelAsset* Channel, const FFluxPrimeCrowdsHitVFXRecord& Record);
	void DiscardPendingHitVFX(const UNiagaraDataChannelAsset* Channel);
	bool QueueDeathVFX(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel, FName PositionVariable, const FVector& Position);
	void DiscardPendingDeathVFX(const UNiagaraDataChannelAsset* Channel);
	/** Returns a world-local listener ID, or zero if this cosmetic is unavailable. */
	uint64 PreWarmAbilityVFX(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel,
		EFluxPrimeCrowdsAbilityVFX Kind, int32 MaxRecordsPerTick);
	bool QueueAbilityVFX(uint64 ListenerId, EFluxPrimeCrowdsAbilityVFX Kind, const FFluxPrimeCrowdsAbilityVFXRecord& Record);
	UNiagaraComponent* FindListener(const UNiagaraDataChannelAsset* Channel) const;
	int32 GetListenerCount() const { return Listeners.Num(); }
	uint64 GetPublishCount() const { return PublishCount; }
	void ShutdownListeners();
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	UNiagaraComponent* EnsureListener(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel,
		FName PositionVariable, bool bSpawnChannel = false, EFluxPrimeSpawnVFXReason* OutReason = nullptr,
		EFluxPrimeCrowdsAbilityVFX AbilityKind = EFluxPrimeCrowdsAbilityVFX::None);
	FFluxPrimeCrowdsVFXListener* FindListenerEntry(const UNiagaraDataChannelAsset* Channel);
	bool CanUseAbilityVFX() const;
	bool IsAbilityListenerReady(const FFluxPrimeCrowdsVFXListener& Entry) const;
	void FlushAbilityVFX(UWorld* World, FFluxPrimeCrowdsVFXListener& Entry);
	EFluxPrimeSpawnVFXReason GetSpawnVFXWorldRejection(const UWorld* World) const;
	void FlushSpawnVFX(UWorld* World, FFluxPrimeCrowdsVFXListener& Entry);
	EFluxPrimeSpawnVFXReason WriteSpawnBatch(UWorld* World, const FFluxPrimeCrowdsVFXListener& Entry);
	void DiscardSpawnBatch(FFluxPrimeCrowdsVFXListener& Entry, const TCHAR* Reason);
	bool WritePositions(UNiagaraDataChannelAsset* Channel, FName PositionVariable, TConstArrayView<FVector> Positions,
		bool bVisibleToGPU, const FString& DebugSource);
	void OnWorldTickStart(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	void OnWorldPreActorTick(UWorld* World, ELevelTick TickType, float DeltaSeconds);

#if WITH_DEV_AUTOMATION_TESTS
	friend class FFluxPrimeHitVFXTest;
	friend class FFluxPrimeHitVFXTriggerPolicyTest;
	friend class FFluxPrimeCrowdsCosmeticNDCTest;
	friend class FFluxPrimeCrowdsCosmeticClientTest;
	friend class FFluxPrimeCrowdsSpawnVFXActivationTest;
	friend class FFluxPrimeCrowdsSpawnVFXBatchTest;
	friend class FFluxPrimeCrowdsAbilityVFXTest;
	friend class FFluxPrimeProjectileImpactVFXTest;
	TFunction<bool(const UNiagaraDataChannelAsset*, TConstArrayView<FFluxPrimeCrowdsAbilityVFXRecord>)> AbilityVFXTestWriter;
	uint64 HitVFXWriteAttempts = 0;
	bool bFailNextHitVFXWrite = false;
	TOptional<bool> SpawnRenderingOverride;
	uint64 SpawnWriteAttempts = 0;
	bool bFailNextSpawnWrite = false;
#endif

	UPROPERTY(Transient)
	TArray<FFluxPrimeCrowdsVFXListener> Listeners;
	TMap<FObjectKey, uint64> SpawnLoggedReasons;
	TSet<FObjectKey> SpawnLoggedListeners;
	uint64 PublishCount = 0;
	uint64 NextAbilityListenerId = 1;
	bool bShuttingDown = false;
};
