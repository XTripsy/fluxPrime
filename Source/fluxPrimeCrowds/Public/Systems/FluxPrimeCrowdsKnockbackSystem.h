#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "FluxPrimeCrowdsKnockbackSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FKnockbackSystemDataTagConfig
{
	GENERATED_BODY()

public:
	FKnockbackSystemDataTagConfig()
	{
		EntityDataHealthConfig.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();
		EntityDataVelocityConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	}

	bool IsValid() const
	{
		return EntityDataHealthConfig.EntityDataTag.IsValid()
			&& EntityDataVelocityConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataHealthConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataVelocityConfig;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsKnockbackSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Neutral; }

	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const override
	{
		auto AddConsumer = [this, &Out](const FFluxPrimeDataConfig& Config, const TCHAR* Field)
		{
			FFluxPrimeDataConsumer Consumer;
			Consumer.Config = Config;
			Consumer.Field = Field;
			Consumer.bServer = AvailableOnLocalServer;
			Consumer.bClient = AvailableOnLocalClient;
			Out.Add(MoveTemp(Consumer));
		};

		AddConsumer(DataTagConfig.EntityDataHealthConfig, TEXT("DataTagConfig.EntityDataHealthConfig"));
		AddConsumer(DataTagConfig.EntityDataVelocityConfig, TEXT("DataTagConfig.EntityDataVelocityConfig"));
	}

	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		IsAllDataValid = DataTagConfig.IsValid();

		const int32 countData = dataStores.Num();
		EntityDataHealthID.Init(INDEX_NONE, countData);
		EntityDataDamageTakenID.Init(INDEX_NONE, countData);
		EntityDataConditionAliveID.Init(INDEX_NONE, countData);
		EntityDataVelocityID.Init(INDEX_NONE, countData);

		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("KNOCKBACK SYSTEM :: requires valid Health, DamageTaken, ConditionAlive and Velocity bindings."));
			return;
		}

		for (int32 indexDataId = 0; indexDataId < countData; ++indexDataId)
		{
			FFluxPrimeArchetypeDataStore& dataStore = dataStores[indexDataId];
			TryInitializedData(dataStore, DataTagConfig.EntityDataHealthConfig, EntityDataHealthID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataVelocityConfig, EntityDataVelocityID[indexDataId]);
		}
	}

	void ApplyHitKnockback(
		TArray<FFluxPrimeArchetypeDataStore>& dataStores,
		int32 archetypeIndex,
		int32 rowIndex,
		const FVector& hitDirection,
		int32 maxHealth)
	{
		if (!IsAllDataValid || !dataStores.IsValidIndex(archetypeIndex)) return;

		FFluxPrimeArchetypeDataStore& store = dataStores[archetypeIndex];
		if (rowIndex < 0 || rowIndex >= store.GetActiveEntityCount()) return;

		if (!EntityDataHealthID.IsValidIndex(archetypeIndex)
			|| !EntityDataVelocityID.IsValidIndex(archetypeIndex))
		{
			return;
		}

		const int16 healthID = EntityDataHealthID[archetypeIndex];
		const int16 velocityID = EntityDataVelocityID[archetypeIndex];

		if (!store.IsValidBufferIndex(healthID)
			|| !store.IsValidBufferIndex(velocityID)
			|| rowIndex >= store.GetElementCount(healthID)
			|| rowIndex >= store.GetElementCount(velocityID))
		{
			return;
		}

		const auto* health = reinterpret_cast<const FFluxPrimeWrapperInt16*>(store.GetRawBufferData(healthID));
		auto* velocity = reinterpret_cast<FVector*>(store.GetRawBufferData(velocityID));
		if (!health || !velocity) return;

		const int32 preHitHealth = static_cast<int32>(health[rowIndex].ValueInt16);
		if (preHitHealth <= 0) return;

		if (preHitHealth <= 0)
		{
			velocity[rowIndex] = FVector::ZeroVector;
			return;
		}

		if (maxHealth <= 0 || hitDirection.ContainsNaN()) return;

		const FVector dir2D = hitDirection.GetSafeNormal2D();
		if (dir2D.IsNearlyZero()) return;

		const float impulseSpeed = ComputeHealthScaledSpeed(preHitHealth, maxHealth);
		if (impulseSpeed <= 0.0f) return;

		if (velocity[rowIndex].ContainsNaN())
		{
			velocity[rowIndex] = FVector::ZeroVector;
		}

		velocity[rowIndex] += dir2D * static_cast<double>(impulseSpeed);
		velocity[rowIndex] = velocity[rowIndex].GetClampedToMaxSize2D(static_cast<double>(MaxKnockbackSpeed));
	}

	UPROPERTY(EditAnywhere)
	FKnockbackSystemDataTagConfig DataTagConfig;

	UPROPERTY(EditAnywhere, Category = "Knockback", meta = (ClampMin = "0", Units = "cm/s"))
	float BaseSpeed = 600.0f;

	UPROPERTY(EditAnywhere, Category = "Knockback", meta = (ClampMin = "0"))
	float MinMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, Category = "Knockback", meta = (ClampMin = "0"))
	float MaxMultiplier = 2.0f;

	UPROPERTY(EditAnywhere, Category = "Knockback", meta = (ClampMin = "0.01"))
	float CurveExp = 1.0f;

	UPROPERTY(EditAnywhere, Category = "Knockback", meta = (ClampMin = "0", Units = "cm/s"))
	float MaxKnockbackSpeed = 1200.0f;

private:
	float ComputeHealthScaledSpeed(const int32 effectiveHP, const int32 maxHealth) const
	{
		if (maxHealth <= 0
			|| !FMath::IsFinite(BaseSpeed) || BaseSpeed <= 0.0f
			|| !FMath::IsFinite(MaxKnockbackSpeed) || MaxKnockbackSpeed <= 0.0f
			|| !FMath::IsFinite(MinMultiplier) || !FMath::IsFinite(MaxMultiplier)
			|| !FMath::IsFinite(CurveExp) || CurveExp <= 0.0f)
		{
			return 0.0f;
		}

		const float minMult = FMath::Max(MinMultiplier, 0.0f);
		const float maxMult = FMath::Max(MaxMultiplier, minMult);
		const float missingRatio = FMath::Clamp(1.0f - (static_cast<float>(effectiveHP) / static_cast<float>(maxHealth)), 0.0f, 1.0f);
		const float multiplier = FMath::Clamp(
			minMult + (maxMult - minMult) * FMath::Pow(missingRatio, CurveExp),
			minMult,
			maxMult);

		return FMath::Clamp(BaseSpeed * multiplier, 0.0f, MaxKnockbackSpeed);
	}

	TArray<int16> EntityDataHealthID, EntityDataDamageTakenID, EntityDataConditionAliveID, EntityDataVelocityID;
};
