#include "Data/FluxPrimeCrowdsPayloadData.h"
#include "Serialization/Archive.h"

namespace
{
	template<typename BatchType>
	bool IsValidBatch(const BatchType& Batch)
	{
		return Batch.Version == BatchType::CurrentVersion
			&& !Batch.Records.IsEmpty() && Batch.Records.Num() <= BatchType::MaxRecords
			&& !Batch.Records.ContainsByPredicate([](const auto& Record) { return !Record.IsValid(); });
	}

	template<typename BatchType>
	bool SerializeBatch(FArchive& Ar, BatchType& Batch, bool& bOutSuccess)
	{
		bOutSuccess = false;
		if ((Ar.IsSaving() && !Batch.IsValid()) || (Ar.IsLoading() && Ar.AtEnd()))
		{
			if (Ar.IsLoading()) Batch.Records.Reset();
			Ar.SetError();
			return true;
		}

		uint8 Count = Ar.IsSaving() ? static_cast<uint8>(Batch.Records.Num()) : 0;
		Ar << Batch.Version << Batch.BatchSequence << Count;
		if (Ar.IsError() || Batch.Version != BatchType::CurrentVersion || Count == 0 || Count > BatchType::MaxRecords)
		{
			if (Ar.IsLoading()) Batch.Records.Reset();
			Ar.SetError();
			return true;
		}

		if (Ar.IsLoading()) Batch.Records.SetNum(Count);
		for (auto& Record : Batch.Records)
		{
			if ((Ar.IsLoading() && Ar.AtEnd()) || !Record.Serialize(Ar))
			{
				if (Ar.IsLoading()) Batch.Records.Reset();
				Ar.SetError();
				return true;
			}
		}
		bOutSuccess = true;
		return true;
	}
}

bool FFluxPrimeCrowdsCosmeticPosition::TryEncode(const FVector& Position, FFluxPrimeCrowdsCosmeticPosition& Out)
{
	if (Position.ContainsNaN() || Position.GetAbsMax() > MaxCoordinate) return false;

	Out.X = FMath::RoundToInt32(Position.X);
	Out.Y = FMath::RoundToInt32(Position.Y);
	Out.Z = FMath::RoundToInt32(Position.Z);
	return true;
}

bool FFluxPrimeCrowdsCosmeticPosition::IsValid() const
{
	return X >= -MaxCoordinate && X <= MaxCoordinate
		&& Y >= -MaxCoordinate && Y <= MaxCoordinate
		&& Z >= -MaxCoordinate && Z <= MaxCoordinate;
}

bool FFluxPrimeCrowdsCosmeticPosition::Serialize(FArchive& Ar)
{
	const auto SerializeCoordinate = [&Ar](int32& Coordinate)
	{
		// Bytes are explicit so sign extension is independent of host representation.
		const uint32 Packed = static_cast<uint32>(Coordinate);
		uint8 Low = static_cast<uint8>(Packed);
		uint8 Middle = static_cast<uint8>(Packed >> 8);
		uint8 High = static_cast<uint8>(Packed >> 16);
		Ar << Low << Middle << High;
		if (Ar.IsLoading())
		{
			Coordinate = int32(Low) | (int32(Middle) << 8) | (int32(High) << 16);
			if (High & 0x80) Coordinate -= 1 << 24;
		}
	};
	SerializeCoordinate(X);
	SerializeCoordinate(Y);
	SerializeCoordinate(Z);
	return !Ar.IsError() && IsValid();
}

uint16 FFluxPrimeCrowdsHitCosmeticRecord::EncodeYaw(double Radians)
{
	const double Wrapped = FMath::UnwindRadians(Radians);
	return static_cast<uint16>(FMath::RoundToInt32(
		FMath::Clamp((Wrapped + UE_DOUBLE_PI) / (2.0 * UE_DOUBLE_PI), 0.0, 1.0) * MAX_uint16));
}

double FFluxPrimeCrowdsHitCosmeticRecord::DecodeYaw() const
{
	return (double(DirectionYaw) / MAX_uint16) * (2.0 * UE_DOUBLE_PI) - UE_DOUBLE_PI;
}

bool FFluxPrimeCrowdsHitCosmeticRecord::IsValid() const
{
	return Flags != 0 && (Flags & ~(KnockbackVFX | HitReaction)) == 0
		&& ArchetypeIndex <= MAX_int8 && Position.IsValid();
}

bool FFluxPrimeCrowdsHitCosmeticRecord::Serialize(FArchive& Ar)
{
	Ar << Flags << ArchetypeIndex;
	if (!Position.Serialize(Ar)) return false;
	Ar << DirectionYaw << ImpulseCmPerSec;
	return !Ar.IsError() && IsValid();
}

bool FFluxPrimeCrowdsDeathVFXRecord::Serialize(FArchive& Ar)
{
	Ar << EffectProfile;
	return Position.Serialize(Ar) && IsValid();
}

bool FFluxPrimeCrowdsHitCosmeticBatchPayload::IsValid() const
{
	return IsValidBatch(*this);
}

bool FFluxPrimeCrowdsHitCosmeticBatchPayload::NetSerialize(FArchive& Ar, UPackageMap*, bool& bOutSuccess)
{
	return SerializeBatch(Ar, *this, bOutSuccess);
}

bool FFluxPrimeCrowdsDeathVFXBatchPayload::IsValid() const
{
	return IsValidBatch(*this);
}

bool FFluxPrimeCrowdsDeathVFXBatchPayload::NetSerialize(FArchive& Ar, UPackageMap*, bool& bOutSuccess)
{
	return SerializeBatch(Ar, *this, bOutSuccess);
}
