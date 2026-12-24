#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "FluxPrimeNotifyBase.generated.h"

class UWorld;

/**
 * Borrowed initialization inputs passed to generic and Tier-2 custom animation notifies.
 *
 * Notifies must resolve buffer IDs and NotifyID during InitializeNotify() rather than
 * retaining references to this struct.
 */
struct FLUXPRIME_API FFluxPrimeNotifyInitContext
{
	UWorld* World = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;
	TConstArrayView<FGameplayTag> GlobalNotifyTags;
	bool bHasAuthority = false;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeNotifyBase
{
	GENERATED_BODY()

public:
	virtual ~FFluxPrimeNotifyBase() = default;

	/** Polymorphic initialization entry point overridden by generic and Tier-2 custom notifies. */
	virtual void InitializeNotify(const FFluxPrimeNotifyInitContext& Context)
	{
	}

	/**
	 * Optional per-archetype request-notify buffer ID used by FFluxPrimeBaseAnimationNotifySystem
	 * to enable the shared-buffer fast-skip path when all notifies watch the same request buffer.
	 * Returning INDEX_NONE disables fast-skip for that archetype and falls back to full scan safely.
	 */
	virtual int16 GetRequestNotifyDataID(int32 IndexDataID) const { return INDEX_NONE; }

	virtual void ExecuteNotify(const uint16 indexDataID, const uint16 indexMember, FFluxPrimeArchetypeDataStore& dataStore)
	{
	}

	/** Read-only access for editor validation; the serialized property stays protected. */
	FGameplayTag GetNotifyTag() const { return NotifyTag; }

	int32 GetNotifyID() const { return NotifyID; }

	bool IsDataValid() const { return IsAllDataValid; }

	bool CanSkipEmptyRequest() const { return IsAllDataValid && NotifyID != INDEX_NONE; }

	/** Optional classification used by animation variant policy checks. Defaults to Unknown (fail-closed). */
	virtual EFluxPrimeAnimationAuthorityPolicy GetAnimationAuthorityPolicy() const
	{
		return EFluxPrimeAnimationAuthorityPolicy::Unknown;
	}

	/** Nested data consumers declared by this notify fragment. */
	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const
	{
	}

	/** Domain/fragment configuration invariants for authoring validation. */
	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		TArray<FFluxPrimeConfigDiagnostic>& Out) const
	{
	}

protected:
	/** Resolves NotifyID from GlobalNotifyTags; marks the notify invalid if missing or unregistered. */
	bool TryResolveNotifyID(TConstArrayView<FGameplayTag> GlobalNotifyTags)
	{
		NotifyID = FFluxPrimeGlobalNotifyTable::FindNotifyID(GlobalNotifyTags, NotifyTag);
		if (NotifyID < 0)
		{
			NotifyID = INDEX_NONE;
			IsAllDataValid = false;
			return false;
		}
		return true;
	}

	void TryInitializedData(FFluxPrimeArchetypeDataStore& dataStore, FFluxPrimeDataConfig dataConfig, int16& dataID)
	{
		dataID = INDEX_NONE;
		FGameplayTag dataTag = dataConfig.EntityDataTag;
		UScriptStruct* dataType = dataConfig.ExpectedStructType;

		if (!IsAllDataValid) return;
		IsAllDataValid = dataStore.TryResolveTag(dataTag, dataType, dataID);
	}

	UPROPERTY(EditAnywhere, meta = (AllowPrivateAccess = true))
	FGameplayTag NotifyTag;

	int32 NotifyID = INDEX_NONE;
	bool IsAllDataValid = true;
};
