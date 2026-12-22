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
	UNiagaraComponent* FindListener(const UNiagaraDataChannelAsset* Channel) const;
	int32 GetListenerCount() const { return Listeners.Num(); }
	uint64 GetPublishCount() const { return PublishCount; }
	void ShutdownListeners();
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	UNiagaraComponent* EnsureListener(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel,
		FName PositionVariable, bool bSpawnChannel = false, EFluxPrimeSpawnVFXReason* OutReason = nullptr);
	FFluxPrimeCrowdsVFXListener* FindListenerEntry(const UNiagaraDataChannelAsset* Channel);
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
	bool bShuttingDown = false;
};
