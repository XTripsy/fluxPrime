#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "FluxPrimeCrowdsVFXSubsystem.h"
#include "Engine/World.h"
#include "Generics/Systems/Ability/FluxPrimeBaseAbility.h"
#include "Kismet/GameplayStatics.h"
#include "FluxPrimeCrowdsMeleeAbility.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsMeleeAbilitySystemsContext
{
	GENERATED_BODY()
	
	UPROPERTY()
	TObjectPtr<UWorld> world;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsMeleeAbility : public FFluxPrimeBaseAbility
{
	GENERATED_BODY()
	
public:
	void InitializedMeleeAbilitySystems(FFluxPrimeCrowdsMeleeAbilitySystemsContext context)
	{
		check(context.world);
		
		World = context.world;
		MeleeVFXListenerId = 0;
		if (auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>())
		{
			MeleeVFXListenerId = VFX->PreWarmAbilityVFX(MeleeVFXSystem, MeleeVFXDataChannel,
				EFluxPrimeCrowdsAbilityVFX::MeleeExecution, MaxMeleeVFXPerTick);
		}
	}
	
	virtual void Execute(FVector location, FRotator rotation, float damage) override
	{
		FCollisionQueryParams params(SCENE_QUERY_STAT(AbilityMeleeTrace), false);

		FHitResult hit;
		const FVector forward = rotation.Vector();

		const FVector start = location + FVector::UpVector * TraceHeightOffset;
		const FVector end   = start + forward * TraceForwardDistance;

		if (MeleeVFXListenerId != 0)
		{
			if (auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>())
			{
				VFX->QueueAbilityVFX(MeleeVFXListenerId, EFluxPrimeCrowdsAbilityVFX::MeleeExecution,
					{start + forward * MeleeVFXForwardOffset, forward});
			}
		}

		const bool bHit = World->SweepSingleByChannel(
			hit,
			start,
			end,
			FQuat::Identity,
			TraceChannel,
			FCollisionShape::MakeSphere(TraceSphereRadius),
			params
		);

		if (!bHit) return;

		UGameplayStatics::ApplyDamage(
				hit.GetActor(),
				damage,
				nullptr,
				nullptr,
				nullptr);
		
		UE_LOG(LogFluxPrime, Verbose, TEXT("Melee ability dealt %f damage to %s"), damage,
			hit.GetActor() ? *hit.GetActor()->GetName() : TEXT("null actor"));
	}

	UPROPERTY(EditAnywhere, Category = "Melee", meta = (ClampMin = "0", Units = "cm"))
	float TraceForwardDistance = 200.0f;
	UPROPERTY(EditAnywhere, Category = "Melee", meta = (ClampMin = "0", Units = "cm"))
	float TraceSphereRadius = 50.0f;
	UPROPERTY(EditAnywhere, Category = "Melee", meta = (Units = "cm"))
	float TraceHeightOffset = 75.0f;
	UPROPERTY(EditAnywhere, Category = "Melee")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Pawn;

	UPROPERTY(EditAnywhere, Category = "Melee|Execution VFX")
	TObjectPtr<UNiagaraSystem> MeleeVFXSystem = nullptr;
	UPROPERTY(EditAnywhere, Category = "Melee|Execution VFX")
	TObjectPtr<UNiagaraDataChannelAsset> MeleeVFXDataChannel = nullptr;
	UPROPERTY(EditAnywhere, Category = "Melee|Execution VFX", meta = (Units = "cm"))
	float MeleeVFXForwardOffset = 0.0f;
	UPROPERTY(EditAnywhere, Category = "Melee|Execution VFX", meta = (ClampMin = "1"))
	int32 MaxMeleeVFXPerTick = 256;

private:
	UPROPERTY()
	TObjectPtr<UWorld> World;
	uint64 MeleeVFXListenerId = 0;
};
