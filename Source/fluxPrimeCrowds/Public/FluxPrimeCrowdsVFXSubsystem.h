#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "FluxPrimeCrowdsVFXSubsystem.generated.h"

class UNiagaraSystem;
class UNiagaraComponent;
class UNiagaraDataChannelAsset;

struct FFluxPrimeCrowdsKnockbackVFXRecord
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

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraDataChannelAsset> Channel = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Component = nullptr;
	UPROPERTY(Transient)
	FName PositionVariable;
	bool bKnockbackChannel = false;
	TArray<FFluxPrimeCrowdsKnockbackVFXRecord> PendingKnockback;
	TArray<FVector> PendingDeathPositions;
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
	bool PreWarmKnockbackListener(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel);
	bool QueueKnockback(const UNiagaraDataChannelAsset* Channel, const FFluxPrimeCrowdsKnockbackVFXRecord& Record);
	void DiscardPendingKnockback(const UNiagaraDataChannelAsset* Channel);
	bool QueueDeathVFX(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel, FName PositionVariable, const FVector& Position);
	void DiscardPendingDeathVFX(const UNiagaraDataChannelAsset* Channel);
	UNiagaraComponent* FindListener(const UNiagaraDataChannelAsset* Channel) const;
	int32 GetListenerCount() const { return Listeners.Num(); }
	uint64 GetPublishCount() const { return PublishCount; }
	void ShutdownListeners();
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	UNiagaraComponent* EnsureListener(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel, FName PositionVariable);
	FFluxPrimeCrowdsVFXListener* FindListenerEntry(const UNiagaraDataChannelAsset* Channel);
	bool WritePositions(UNiagaraDataChannelAsset* Channel, FName PositionVariable, TConstArrayView<FVector> Positions);
	void OnWorldTickStart(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	void OnWorldPreActorTick(UWorld* World, ELevelTick TickType, float DeltaSeconds);

#if WITH_DEV_AUTOMATION_TESTS
	friend class FFluxPrimeKnockbackVFXTest;
	friend class FFluxPrimeKnockbackHitPolicyTest;
	friend class FFluxPrimeCrowdsCosmeticNDCTest;
	uint64 KnockbackWriteAttempts = 0;
	bool bFailNextKnockbackWrite = false;
#endif

	UPROPERTY(Transient)
	TArray<FFluxPrimeCrowdsVFXListener> Listeners;
	uint64 PublishCount = 0;
	bool bShuttingDown = false;
};
