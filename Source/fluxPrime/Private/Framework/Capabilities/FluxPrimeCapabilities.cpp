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
}
