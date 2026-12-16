#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseTransition.h"
#include "UObject/ReflectedTypeAccessors.h"
#include "FluxPrimeCoreTransitions.generated.h"

/**
 * Comparison operator for core domain-agnostic threshold transitions.
 * Intentionally distinct from fluxPrimeCrowds::EFluxPrimeComparison to avoid UHT collisions.
 */
UENUM(BlueprintType)
enum class EFluxPrimeCompareOp : uint8
{
	Equal           UMETA(DisplayName = "=="),
	NotEqual        UMETA(DisplayName = "!="),
	GreaterThan     UMETA(DisplayName = ">"),
	GreaterEqual    UMETA(DisplayName = ">="),
	LessThan        UMETA(DisplayName = "<"),
	LessEqual       UMETA(DisplayName = "<=")
};

namespace FluxPrimeCoreCompare
{
	inline bool CompareFloat(const float Lhs, const float Rhs, const EFluxPrimeCompareOp Op)
	{
		switch (Op)
		{
		case EFluxPrimeCompareOp::Equal:
			return FMath::IsNearlyEqual(Lhs, Rhs, KINDA_SMALL_NUMBER);
		case EFluxPrimeCompareOp::NotEqual:
			return !FMath::IsNearlyEqual(Lhs, Rhs, KINDA_SMALL_NUMBER);
		case EFluxPrimeCompareOp::GreaterThan:
			return Lhs > Rhs;
		case EFluxPrimeCompareOp::GreaterEqual:
			return Lhs >= Rhs;
		case EFluxPrimeCompareOp::LessThan:
			return Lhs < Rhs;
		case EFluxPrimeCompareOp::LessEqual:
			return Lhs <= Rhs;
		default:
			return false;
		}
	}

	inline bool CompareInt64(const int64 Lhs, const int64 Rhs, const EFluxPrimeCompareOp Op)
	{
		switch (Op)
		{
		case EFluxPrimeCompareOp::Equal:
			return Lhs == Rhs;
		case EFluxPrimeCompareOp::NotEqual:
			return Lhs != Rhs;
		case EFluxPrimeCompareOp::GreaterThan:
			return Lhs > Rhs;
		case EFluxPrimeCompareOp::GreaterEqual:
			return Lhs >= Rhs;
		case EFluxPrimeCompareOp::LessThan:
			return Lhs < Rhs;
		case EFluxPrimeCompareOp::LessEqual:
			return Lhs <= Rhs;
		default:
			return false;
		}
	}
}

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeDistanceTransitionDataTagConfig
{
	GENERATED_BODY()

public:
	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid()
			&& EntityDataTargetLocationConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataTargetLocationConfig = {};
};

/** Domain-agnostic 2D distance comparison between Location and TargetLocation FVector buffers. */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeDistanceTransition : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()

public:
	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& DataStores)
	{
		IsAllDataValid = true;
		const int32 StoreCount = DataStores.Num();
		EntityDataLocationID.Init(INDEX_NONE, StoreCount);
		EntityDataTargetLocationID.Init(INDEX_NONE, StoreCount);

		UScriptStruct* const VectorStruct = TBaseStructure<FVector>::Get();
		if (DataTagConfig.EntityDataLocationConfig.ExpectedStructType != VectorStruct ||
			DataTagConfig.EntityDataTargetLocationConfig.ExpectedStructType != VectorStruct)
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("CORE DISTANCE TRANSITION :: Location and TargetLocation configs must expect FVector."));
			return;
		}

		for (int32 StoreIndex = 0; StoreIndex < StoreCount; ++StoreIndex)
		{
			TryInitializedData(DataStores[StoreIndex], DataTagConfig.EntityDataLocationConfig,
				EntityDataLocationID[StoreIndex]);
			TryInitializedData(DataStores[StoreIndex], DataTagConfig.EntityDataTargetLocationConfig,
				EntityDataTargetLocationID[StoreIndex]);
		}
	}

	virtual bool ExecuteTransition(int32 IndexDataID, int32 IndexEntity,
		FFluxPrimeArchetypeDataStore& DataStore) override
	{
		if (!IsAllDataValid)
		{
			return false;
		}

		if (!EntityDataLocationID.IsValidIndex(IndexDataID) ||
			!EntityDataTargetLocationID.IsValidIndex(IndexDataID))
		{
			return false;
		}

		const int16 LocationBufferID = EntityDataLocationID[IndexDataID];
		const int16 TargetBufferID = EntityDataTargetLocationID[IndexDataID];
		if (!DataStore.IsValidBufferIndex(LocationBufferID) ||
			!DataStore.IsValidBufferIndex(TargetBufferID))
		{
			return false;
		}

		if (IndexEntity < 0 || IndexEntity >= DataStore.GetActiveEntityCount() ||
			IndexEntity >= DataStore.GetElementCount(LocationBufferID) ||
			IndexEntity >= DataStore.GetElementCount(TargetBufferID))
		{
			return false;
		}

		const FVector* Locations = reinterpret_cast<const FVector*>(DataStore.GetRawBufferData(LocationBufferID));
		const FVector* TargetLocations = reinterpret_cast<const FVector*>(DataStore.GetRawBufferData(TargetBufferID));
		if (!Locations || !TargetLocations)
		{
			return false;
		}

		const float Distance = static_cast<float>(FVector::Dist2D(Locations[IndexEntity], TargetLocations[IndexEntity]));
		return FluxPrimeCoreCompare::CompareFloat(Distance, Threshold, Comparison);
	}

	bool IsDataValid() const { return IsAllDataValid; }

	UPROPERTY(EditAnywhere, Category = "Transition")
	FFluxPrimeDistanceTransitionDataTagConfig DataTagConfig;

	UPROPERTY(EditAnywhere, Category = "Transition")
	float Threshold = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Transition")
	EFluxPrimeCompareOp Comparison = EFluxPrimeCompareOp::LessEqual;

private:
	void TryInitializedData(FFluxPrimeArchetypeDataStore& DataStore, const FFluxPrimeDataConfig& DataConfig,
		int16& DataID)
	{
		DataID = INDEX_NONE;
		if (!IsAllDataValid)
		{
			return;
		}

		IsAllDataValid = DataStore.TryResolveTag(DataConfig.EntityDataTag, DataConfig.ExpectedStructType, DataID);
	}

	TArray<int16> EntityDataLocationID;
	TArray<int16> EntityDataTargetLocationID;
	bool IsAllDataValid = true;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBoolTransitionDataTagConfig
{
	GENERATED_BODY()

public:
	bool IsValid() const
	{
		return EntityDataBoolConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataBoolConfig = {};
};

/** Domain-agnostic transition firing when a FFluxPrimeWrapperBool column equals bExpectedValue. */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBoolTransition : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()

public:
	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& DataStores)
	{
		IsAllDataValid = true;
		EntityDataBoolID.Init(INDEX_NONE, DataStores.Num());

		if (DataTagConfig.EntityDataBoolConfig.ExpectedStructType != FFluxPrimeWrapperBool::StaticStruct())
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("CORE BOOL TRANSITION :: EntityDataBoolConfig must expect FFluxPrimeWrapperBool."));
			return;
		}

		for (int32 StoreIndex = 0; StoreIndex < DataStores.Num(); ++StoreIndex)
		{
			TryInitializedData(DataStores[StoreIndex], DataTagConfig.EntityDataBoolConfig,
				EntityDataBoolID[StoreIndex]);
		}
	}

	virtual bool ExecuteTransition(int32 IndexDataID, int32 IndexEntity,
		FFluxPrimeArchetypeDataStore& DataStore) override
	{
		if (!IsAllDataValid || !EntityDataBoolID.IsValidIndex(IndexDataID))
		{
			return false;
		}

		const int16 BoolBufferID = EntityDataBoolID[IndexDataID];
		if (!DataStore.IsValidBufferIndex(BoolBufferID))
		{
			return false;
		}

		if (IndexEntity < 0 || IndexEntity >= DataStore.GetActiveEntityCount() ||
			IndexEntity >= DataStore.GetElementCount(BoolBufferID))
		{
			return false;
		}

		const FFluxPrimeWrapperBool* BoolBuffer =
			reinterpret_cast<const FFluxPrimeWrapperBool*>(DataStore.GetRawBufferData(BoolBufferID));
		if (!BoolBuffer)
		{
			return false;
		}

		return BoolBuffer[IndexEntity].ValueBool == bExpectedValue;
	}

	bool IsDataValid() const { return IsAllDataValid; }

	UPROPERTY(EditAnywhere, Category = "Transition")
	FFluxPrimeBoolTransitionDataTagConfig DataTagConfig;

	UPROPERTY(EditAnywhere, Category = "Transition")
	bool bExpectedValue = true;

private:
	void TryInitializedData(FFluxPrimeArchetypeDataStore& DataStore, const FFluxPrimeDataConfig& DataConfig,
		int16& DataID)
	{
		DataID = INDEX_NONE;
		if (!IsAllDataValid)
		{
			return;
		}

		IsAllDataValid = DataStore.TryResolveTag(DataConfig.EntityDataTag, DataConfig.ExpectedStructType, DataID);
	}

	TArray<int16> EntityDataBoolID;
	bool IsAllDataValid = true;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeIntThresholdTransitionDataTagConfig
{
	GENERATED_BODY()

public:
	bool IsValid() const
	{
		return EntityDataIntConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataIntConfig = {};
};

/**
 * Domain-agnostic integer threshold transition supporting any FluxPrime integer wrapper buffer
 * (Int8, Int16, Int32, Uint8, Uint16, Uint32) compared against Threshold using EFluxPrimeCompareOp.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeIntThresholdTransition : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()

public:
	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& DataStores)
	{
		IsAllDataValid = true;
		StorageKind = EIntStorageKind::None;
		EntityDataIntID.Init(INDEX_NONE, DataStores.Num());

		StorageKind = ResolveStorageKind(DataTagConfig.EntityDataIntConfig.ExpectedStructType);
		if (StorageKind == EIntStorageKind::None)
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("CORE INT THRESHOLD TRANSITION :: EntityDataIntConfig must expect a FluxPrime integer wrapper struct."));
			return;
		}

		for (int32 StoreIndex = 0; StoreIndex < DataStores.Num(); ++StoreIndex)
		{
			TryInitializedData(DataStores[StoreIndex], DataTagConfig.EntityDataIntConfig,
				EntityDataIntID[StoreIndex]);
		}
	}

	virtual bool ExecuteTransition(int32 IndexDataID, int32 IndexEntity,
		FFluxPrimeArchetypeDataStore& DataStore) override
	{
		if (!IsAllDataValid || StorageKind == EIntStorageKind::None || !EntityDataIntID.IsValidIndex(IndexDataID))
		{
			return false;
		}

		const int16 IntBufferID = EntityDataIntID[IndexDataID];
		if (!DataStore.IsValidBufferIndex(IntBufferID))
		{
			return false;
		}

		if (IndexEntity < 0 || IndexEntity >= DataStore.GetActiveEntityCount() ||
			IndexEntity >= DataStore.GetElementCount(IntBufferID))
		{
			return false;
		}

		const uint8* RawBuffer = DataStore.GetRawBufferData(IntBufferID);
		if (!RawBuffer)
		{
			return false;
		}

		int64 CurrentValue = 0;
		switch (StorageKind)
		{
		case EIntStorageKind::Int8:
			CurrentValue = reinterpret_cast<const FFluxPrimeWrapperInt8*>(RawBuffer)[IndexEntity].ValueInt8;
			break;
		case EIntStorageKind::Int16:
			CurrentValue = reinterpret_cast<const FFluxPrimeWrapperInt16*>(RawBuffer)[IndexEntity].ValueInt16;
			break;
		case EIntStorageKind::Int32:
			CurrentValue = reinterpret_cast<const FFluxPrimeWrapperInt32*>(RawBuffer)[IndexEntity].ValueInt32;
			break;
		case EIntStorageKind::Uint8:
			CurrentValue = reinterpret_cast<const FFluxPrimeWrapperUint8*>(RawBuffer)[IndexEntity].ValueUint8;
			break;
		case EIntStorageKind::Uint16:
			CurrentValue = reinterpret_cast<const FFluxPrimeWrapperUint16*>(RawBuffer)[IndexEntity].ValueUint16;
			break;
		case EIntStorageKind::Uint32:
			CurrentValue = reinterpret_cast<const FFluxPrimeWrapperUint32*>(RawBuffer)[IndexEntity].ValueUint32;
			break;
		default:
			return false;
		}

		return FluxPrimeCoreCompare::CompareInt64(CurrentValue, static_cast<int64>(Threshold), Comparison);
	}

	bool IsDataValid() const { return IsAllDataValid; }

	UPROPERTY(EditAnywhere, Category = "Transition")
	FFluxPrimeIntThresholdTransitionDataTagConfig DataTagConfig;

	UPROPERTY(EditAnywhere, Category = "Transition")
	int32 Threshold = 0;

	UPROPERTY(EditAnywhere, Category = "Transition")
	EFluxPrimeCompareOp Comparison = EFluxPrimeCompareOp::LessEqual;

private:
	enum class EIntStorageKind : uint8
	{
		None,
		Int8,
		Int16,
		Int32,
		Uint8,
		Uint16,
		Uint32
	};

	static EIntStorageKind ResolveStorageKind(const UScriptStruct* StructType)
	{
		if (!StructType)
		{
			return EIntStorageKind::None;
		}
		if (StructType == FFluxPrimeWrapperInt8::StaticStruct())
		{
			return EIntStorageKind::Int8;
		}
		if (StructType == FFluxPrimeWrapperInt16::StaticStruct())
		{
			return EIntStorageKind::Int16;
		}
		if (StructType == FFluxPrimeWrapperInt32::StaticStruct())
		{
			return EIntStorageKind::Int32;
		}
		if (StructType == FFluxPrimeWrapperUint8::StaticStruct())
		{
			return EIntStorageKind::Uint8;
		}
		if (StructType == FFluxPrimeWrapperUint16::StaticStruct())
		{
			return EIntStorageKind::Uint16;
		}
		if (StructType == FFluxPrimeWrapperUint32::StaticStruct())
		{
			return EIntStorageKind::Uint32;
		}
		return EIntStorageKind::None;
	}

	void TryInitializedData(FFluxPrimeArchetypeDataStore& DataStore, const FFluxPrimeDataConfig& DataConfig,
		int16& DataID)
	{
		DataID = INDEX_NONE;
		if (!IsAllDataValid)
		{
			return;
		}

		IsAllDataValid = DataStore.TryResolveTag(DataConfig.EntityDataTag, DataConfig.ExpectedStructType, DataID);
	}

	TArray<int16> EntityDataIntID;
	EIntStorageKind StorageKind = EIntStorageKind::None;
	bool IsAllDataValid = true;
};
