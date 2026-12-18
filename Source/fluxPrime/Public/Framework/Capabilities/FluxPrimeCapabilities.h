// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "StructUtils/StructView.h"
#include "UObject/SoftObjectPath.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"

class UFluxPrimeBaseEntityConfiguration;
class UFluxPrimeDebugConfiguration;
class UFluxPrimeEntityCatalogConfiguration;
class UFluxPrimeModuleConfiguration;
class UFluxPrimeSystemsConfiguration;
struct FFluxPrimeBaseStateTransition;

/**
 * Editor-neutral capability contracts.
 *
 * These types let authoring/validation code reason about a FluxPrime profile
 * without including or casting to a concrete domain. They are runtime-only:
 * no Slate, UnrealEd, transaction, or editor diagnostic type crosses this
 * boundary. Capability queries are for authoring/validation, never per-entity
 * simulation.
 */

enum class EFluxPrimeConfigRole : uint8
{
	Any,
	Server,
	Client
};

enum class EFluxPrimeConfigSeverity : uint8
{
	Info,
	Warning,
	Error
};

enum class EFluxPrimeValidationPass : uint8
{
	Configuration,
	Role,
	Draft,
	CatalogEntry
};

enum class EFluxPrimeModuleRole : uint8
{
	Other,
	Data,
	Systems,
	Spawner
};

enum class EFluxPrimeOrderClass : uint8
{
	/** Early target acquisition or sensing that runs before pathfinding and state evaluation. */
	PreSimulation,
	/** Pathfinding, navmesh projection, and cell-id refresh. */
	Navigation,
	/** Spatial neighbor separation; writes avoidance acceleration before kinematic integration. */
	Boids,
	/** Authoritative health/damage resolution before state transitions inspect alive/health buffers. */
	Health,
	/** State execution and transition evaluation before kinematic movement integration. */
	StateMachine,
	/** Core kinematic simulation and alignment that must run before replication captures state. */
	Prerequisite,
	/** Animation playback and notify triggering. */
	Animation,
	/** Dispatches triggered animation notify handlers. */
	Notify,
	/** Executes ability requests emitted by states or notifies. */
	Ability,
	/** Reclaims dead/pooled rows and relocates presentation data before snapshot capture and rendering. */
	Compact,
	/** Captures replicated state; must run before interpolation and after authoritative simulation. */
	Snapshot,
	/** Unconstrained systems with no relative ordering dependency. */
	Neutral,
	/** Client-side transform interpolation from replicated snapshot samples. */
	Interpolation,
	/** Final presentation transform batch update. */
	Render
};

/** A diagnostic in editor-neutral form. Editors translate it into their own type. */
struct FLUXPRIME_API FFluxPrimeConfigDiagnostic
{
	EFluxPrimeConfigSeverity Severity = EFluxPrimeConfigSeverity::Info;
	EFluxPrimeConfigRole Role = EFluxPrimeConfigRole::Any;
	FName Code;
	FSoftObjectPath Asset;
	FString Field;
	FString Message;
	FString Correction;
};

/** One referenced asset slot on an entity configuration. Slots are opaque names. */
struct FLUXPRIME_API FFluxPrimeConfigReference
{
	FName Slot;
	FSoftObjectPath Asset;
	FSoftClassPath ExpectedClass;
	bool bRequiredForRegistration = false;
};

/** A datastore/schema consumer. Holds a value copy, never a fragment pointer. */
struct FLUXPRIME_API FFluxPrimeDataConsumer
{
	FFluxPrimeDataConfig Config;
	FString Field;
	FSoftObjectPath Owner;
	bool bServer = false;
	bool bClient = false;
};

/** Ordered global tags with explicit index mappings and duplicate diagnostics. */
struct FLUXPRIME_API FFluxPrimeGlobalTagSnapshot
{
	/** State tags in first-seen registration order. */
	TArray<FGameplayTag> StateTags;

	/** Notify tags in first-seen registration order. */
	TArray<FGameplayTag> NotifyTags;

	/** Tag to runtime state id. Ids follow StateTags ordering. */
	TMap<FGameplayTag, int32> StateTagIds;

	/** Duplicate tags observed while building the snapshot, in encounter order. */
	TArray<FGameplayTag> DuplicateStateTags;
	TArray<FGameplayTag> DuplicateNotifyTags;

	/** Invalid (empty) tags observed while building the snapshot. */
	TArray<FString> InvalidTagFields;

	bool IsEmpty() const { return StateTags.IsEmpty() && NotifyTags.IsEmpty(); }
};

/** A tag with provenance, so editors can print the exact offending field. */
struct FLUXPRIME_API FFluxPrimeTagFact
{
	FGameplayTag Tag;
	FString Owner;
	FString Field;
	EFluxPrimeConfigRole Role = EFluxPrimeConfigRole::Any;
};

/** A capability id with provenance. Presence is not inferred from tag lists. */
struct FLUXPRIME_API FFluxPrimeCapabilityFact
{
	FName Capability;
	FString Owner;
	FString Field;
	EFluxPrimeConfigRole Role = EFluxPrimeConfigRole::Any;
};

/** Ordered facts about one system, used by generic orchestration. */
struct FLUXPRIME_API FFluxPrimeSystemFacts
{
	TArray<FFluxPrimeTagFact> ProducedNotifyTags;
	TArray<FFluxPrimeTagFact> ConsumedNotifyTags;
	TArray<FFluxPrimeTagFact> AbilityTags;
	TArray<FFluxPrimeCapabilityFact> ProvidedCapabilities;
	TArray<FFluxPrimeCapabilityFact> RequiredCapabilities;
	TArray<FString> FieldPaths;
	bool bServer = false;
	bool bClient = false;

	/** Explicit handler classifications by role. Missing or conflicting facts are unknown. */
	TArray<FFluxPrimeTagFact> GameplayNotifyTags;
	TArray<FFluxPrimeTagFact> CosmeticNotifyTags;
};

/** Ordered facts about one entity configuration. */
struct FLUXPRIME_API FFluxPrimeEntityFacts
{
	TArray<FFluxPrimeTagFact> RequestedAbilityTags;
	TArray<FFluxPrimeCapabilityFact> RequiredCapabilities;
};

/** A proposed catalog entry that is not yet present in the catalog. */
struct FLUXPRIME_API FFluxPrimeCatalogCandidate
{
	/** Borrowed identity; valid only for the synchronous validation call. */
	const UFluxPrimeBaseEntityConfiguration* Identity = nullptr;
	int32 Ordinal = INDEX_NONE;
	int32 PoolCapacity = 0;
	FSoftObjectPath SourceCatalog;
	FSoftObjectPath IdentityOwner;
	/** Exact diagnostic field prefix, for example "Entries[3]". */
	FString FieldPrefix;
};

/**
 * Borrowed effective configuration for one synchronous validation call.
 *
 * Callbacks must not retain the view, store its pointers, mutate packages, or
 * perform transactions. A null Candidate denotes whole-profile validation.
 */
struct FLUXPRIME_API FFluxPrimeConfigurationView
{
	const UFluxPrimeModuleConfiguration* ManagerConfiguration = nullptr;
	const UFluxPrimeSystemsConfiguration* SystemsConfiguration = nullptr;
	const UFluxPrimeDataStoreConfiguration* DataStoreConfiguration = nullptr;
	const UFluxPrimeEntityCatalogConfiguration* EntityCatalog = nullptr;
	const UFluxPrimeDebugConfiguration* DebugConfiguration = nullptr;

	FName Domain = NAME_None;
	EFluxPrimeConfigRole Role = EFluxPrimeConfigRole::Any;
	FFluxPrimeGlobalTagSnapshot GlobalTags;
	const FFluxPrimeCatalogCandidate* Candidate = nullptr;
};

/** Manager-side configuration references, with explicit optionality. */
struct FLUXPRIME_API FFluxPrimeManagerConfigurationAssets
{
	const UFluxPrimeModuleConfiguration* ManagerConfiguration = nullptr;
	const UFluxPrimeEntityCatalogConfiguration* EntityCatalog = nullptr;
	const UFluxPrimeDebugConfiguration* DebugConfiguration = nullptr;

	bool bManagerRequired = true;
	bool bCatalogRequired = true;
	bool bDebugOptional = true;
};

/** Fixed validation callback shapes used by domain descriptors. */
using FFluxPrimeDomainValidateFn = void (*)(const FFluxPrimeConfigurationView& View,
	EFluxPrimeValidationPass Pass, TArray<FFluxPrimeConfigDiagnostic>& OutDiagnostics);

using FFluxPrimeFragmentValidateFn = void (*)(FConstStructView Fragment,
	const FFluxPrimeConfigurationView& View, EFluxPrimeValidationPass Pass,
	const FSoftObjectPath& Owner, const FString& Field, TArray<FFluxPrimeConfigDiagnostic>& OutDiagnostics);

using FFluxPrimeCanMoveTransitionFn = bool (*)(const FFluxPrimeBaseStateTransition& Wrapper,
	int32 FragmentIndex, int32 Offset, FString& OutError);

namespace FluxPrimeCapabilities
{
	/** Appends a diagnostic with the given severity/code/field provenance. */
	FLUXPRIME_API void AddDiagnostic(TArray<FFluxPrimeConfigDiagnostic>& Out,
		EFluxPrimeConfigSeverity Severity, FName Code, const FString& Field,
		const FString& Message, EFluxPrimeConfigRole Role = EFluxPrimeConfigRole::Any,
		const UObject* Asset = nullptr, const FString& Correction = FString());

	/**
	 * Appends a state tag unless it was already seen. Preserves first-seen order
	 * and records duplicates. Returns the runtime id used for the tag.
	 */
	FLUXPRIME_API int32 AddStateTag(FFluxPrimeGlobalTagSnapshot& Snapshot, FGameplayTag Tag,
		const FString& Field);

	/** Appends a notify tag unless already seen; records duplicates. */
	FLUXPRIME_API void AddNotifyTag(FFluxPrimeGlobalTagSnapshot& Snapshot, FGameplayTag Tag,
		const FString& Field);

	/** Canonical sort rank for system ordering tiers across simulation, replication, interpolation, and render. */
	FLUXPRIME_API int32 GetOrderClassSortKey(EFluxPrimeOrderClass OrderClass);

	/** True when the tier mutates or compacts authoritative state that must precede snapshot capture. */
	FLUXPRIME_API bool MustRunBeforeSnapshot(EFluxPrimeOrderClass OrderClass);

	/** True when the tier must execute before client-side visual interpolation writes presentation transforms. */
	FLUXPRIME_API bool MustRunBeforeInterpolation(EFluxPrimeOrderClass OrderClass);
}
