// Copyright Epic Games, Inc. All Rights Reserved.

#include "Framework/Capabilities/FluxPrimeCapabilities.h"

namespace FluxPrimeCapabilities
{
	void AddDiagnostic(TArray<FFluxPrimeConfigDiagnostic>& Out, const EFluxPrimeConfigSeverity Severity,
		const FName Code, const FString& Field, const FString& Message, const EFluxPrimeConfigRole Role,
		const UObject* Asset, const FString& Correction)
	{
		FFluxPrimeConfigDiagnostic Diagnostic;
		Diagnostic.Severity = Severity;
		Diagnostic.Role = Role;
		Diagnostic.Code = Code;
		Diagnostic.Field = Field;
		Diagnostic.Message = Message;
		Diagnostic.Correction = Correction;
		if (Asset)
		{
			Diagnostic.Asset = FSoftObjectPath(Asset);
		}
		Out.Add(MoveTemp(Diagnostic));
	}

	int32 AddStateTag(FFluxPrimeGlobalTagSnapshot& Snapshot, const FGameplayTag Tag, const FString& Field)
	{
		if (!Tag.IsValid())
		{
			Snapshot.InvalidTagFields.Add(Field);
			return INDEX_NONE;
		}

		if (const int32* Existing = Snapshot.StateTagIds.Find(Tag))
		{
			Snapshot.DuplicateStateTags.Add(Tag);
			return *Existing;
		}

		const int32 Id = Snapshot.StateTags.Add(Tag);
		Snapshot.StateTagIds.Add(Tag, Id);
		return Id;
	}

	void AddNotifyTag(FFluxPrimeGlobalTagSnapshot& Snapshot, const FGameplayTag Tag, const FString& Field)
	{
		if (!Tag.IsValid())
		{
			Snapshot.InvalidTagFields.Add(Field);
			return;
		}

		if (Snapshot.NotifyTags.Contains(Tag))
		{
			Snapshot.DuplicateNotifyTags.Add(Tag);
			return;
		}

		Snapshot.NotifyTags.Add(Tag);
	}

	int32 GetOrderClassSortKey(const EFluxPrimeOrderClass OrderClass)
	{
		switch (OrderClass)
		{
		case EFluxPrimeOrderClass::PreSimulation: return 0;
		case EFluxPrimeOrderClass::Navigation: return 1;
		case EFluxPrimeOrderClass::Boids: return 2;
		case EFluxPrimeOrderClass::Health: return 3;
		case EFluxPrimeOrderClass::StateMachine: return 4;
		case EFluxPrimeOrderClass::Prerequisite: return 5;
		case EFluxPrimeOrderClass::Animation: return 6;
		case EFluxPrimeOrderClass::Notify: return 7;
		case EFluxPrimeOrderClass::Ability: return 8;
		case EFluxPrimeOrderClass::Compact: return 9;
		case EFluxPrimeOrderClass::Snapshot: return 10;
		case EFluxPrimeOrderClass::Neutral: return 11;
		case EFluxPrimeOrderClass::Interpolation: return 12;
		case EFluxPrimeOrderClass::Render: return 13;
		default: return 11;
		}
	}

	bool MustRunBeforeSnapshot(const EFluxPrimeOrderClass OrderClass)
	{
		return GetOrderClassSortKey(OrderClass) < GetOrderClassSortKey(EFluxPrimeOrderClass::Snapshot);
	}

	bool MustRunBeforeInterpolation(const EFluxPrimeOrderClass OrderClass)
	{
		return OrderClass != EFluxPrimeOrderClass::Neutral &&
			GetOrderClassSortKey(OrderClass) < GetOrderClassSortKey(EFluxPrimeOrderClass::Interpolation);
	}
}
