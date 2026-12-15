#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "GameplayTagContainer.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "StructUtils/InstancedStruct.h"

class UWorld;
struct FFluxPrimeBaseStateTransition;

/**
 * Static registry of state and transition structs, split by domain name.
 *
 * The runtime executors and the Workbench pickers both read this registry, so a domain that
 * registers its structs here needs no edits in the state machine system or in fluxPrimeEditor.
 * Mirrors FLUXPRIME_REGISTER_DEBUG_SYSTEM, but is always compiled: unlike debug systems, states
 * and transitions execute in Shipping builds.
 *
 * Domain names group pickers and diagnostics. They are not a runtime filter.
 */

struct FLUXPRIME_API FFluxPrimeStateInitContext
{
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;

	/** Untyped for domains without meshes; Crowds passes FFluxPrimeMeshOrientationConfig. */
	const FFluxPrimeMeshOrientationConfig* MeshOrientation = nullptr;

	/** Optional world pointer for states that need world-scoped subsystems or queries. */
	UWorld* World = nullptr;

	/** Borrowed view of the global state tag table (index == runtime int8 state ID). */
	TConstArrayView<FGameplayTag> GlobalStateTags;
};

struct FLUXPRIME_API FFluxPrimeTransitionInitContext
{
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;

	/** Resolves a state tag to the global state id used by the runtime executors. */
	TFunction<int32(FGameplayTag)> GetStateID;

	/** Borrowed view of the global state tag table (index == runtime int8 state ID). */
	TConstArrayView<FGameplayTag> GlobalStateTags;
};

using FFluxPrimeStateInitFn = void (*)(FInstancedStruct&, const FFluxPrimeStateInitContext&);
using FFluxPrimeStateExecuteFn = void (*)(FInstancedStruct&, float, const int32, const int32, FFluxPrimeArchetypeDataStore&);
using FFluxPrimeTransitionInitFn = void (*)(FInstancedStruct&, TArray<FFluxPrimeArchetypeDataStore>&);
using FFluxPrimeTransitionConditionFn = bool (*)(FInstancedStruct&, const int32, const int32, FFluxPrimeArchetypeDataStore&);
using FFluxPrimeTransitionExecuteFn = void (*)(FInstancedStruct&, int8&, const int32, const int32, FFluxPrimeArchetypeDataStore&);
using FFluxPrimeTransitionWrapperInitFn = void (*)(FInstancedStruct&, const FFluxPrimeTransitionInitContext&);

struct FFluxPrimeRegisteredStateType
{
	/** Registered owner module; NAME_None for legacy core-lifetime registrations. */
	FName OwnerModule;
	FName DomainName;
	UScriptStruct* (*GetStruct)() = nullptr;
	FFluxPrimeStateInitFn Init = nullptr;
	FFluxPrimeStateExecuteFn Execute = nullptr;
};

/** One condition struct (BaseStruct FluxPrimeBaseTransition) inside a state's transition wrapper. */
struct FFluxPrimeRegisteredTransitionType
{
	FName OwnerModule;
	FName DomainName;
	UScriptStruct* (*GetStruct)() = nullptr;
	FFluxPrimeTransitionInitFn Init = nullptr;
	FFluxPrimeTransitionConditionFn Condition = nullptr;
};

/** One wrapper struct (BaseStruct FluxPrimeBaseStateTransition) that owns a state's fragments. */
struct FFluxPrimeRegisteredTransitionWrapperType
{
	FName OwnerModule;
	FName DomainName;
	UScriptStruct* (*GetStruct)() = nullptr;
	FFluxPrimeTransitionWrapperInitFn Init = nullptr;
	FFluxPrimeTransitionExecuteFn Execute = nullptr;
	/** Explicit default marker; GetDefaultTransitionWrapper returns the first marked entry. */
	bool bDefaultWrapper = false;
};

/** Neutral numeric limits declared by a domain. */
struct FLUXPRIME_API FFluxPrimeDomainLimits
{
	int32 MaxCatalogEntries = 32767;
	int32 MaxPoolCapacity = 32767;
	int32 MaxGlobalStates = FluxPrimeMaxGlobalStateCount;

	bool bHasSizeRange = false;
	int32 MinSize = 0;
	int32 MaxSize = 0;

	bool bHasHealthRange = false;
	float MinHealth = 0.0f;
	float MaxHealth = 0.0f;
};

/** Role cardinality requirement declared by a domain descriptor. */
struct FLUXPRIME_API FFluxPrimeModuleRequirement
{
	EFluxPrimeModuleRole Role = EFluxPrimeModuleRole::Other;
	int32 MinCount = 0;
	int32 MaxCount = MAX_int32;
	/** Missing requirement is a warning instead of an error. */
	bool bMissingIsWarning = false;
};

/**
 * Runtime-neutral description of one domain.
 *
 * The editor and generic orchestration consume this instead of hardcoding a
 * concrete domain. Deferred type getters are resolved only after reflection is
 * initialized. Callbacks are synchronous and may not mutate packages.
 */
struct FLUXPRIME_API FFluxPrimeDomainDescriptor
{
	FName Domain = NAME_None;
	FName OwnerModule = NAME_None;

	/** Deferred identity class getter; may return nullptr until reflection is ready. */
	UClass* (*GetDefaultIdentityClass)() = nullptr;

	FFluxPrimeDomainLimits Limits;

	/** Role cardinalities; MinCount 0 means optional. */
	TArray<FFluxPrimeModuleRequirement> RequiredModules;

	/** Precedence edges: the first role must appear before the second. */
	TArray<TPair<EFluxPrimeModuleRole, EFluxPrimeModuleRole>> Precedence;

	FFluxPrimeDomainValidateFn Validate = nullptr;
	FFluxPrimeCanMoveTransitionFn CanMoveTransition = nullptr;

	bool bAcceptsNeutralModule = true;
	bool bAcceptsNeutralIdentity = false;
	bool bAcceptsNeutralStates = true;
};

class FLUXPRIME_API FFluxPrimeStateMachineRegistry
{
public:
	static FFluxPrimeStateMachineRegistry& Get();

	void RegisterState(FFluxPrimeRegisteredStateType Entry);
	void RegisterTransition(FFluxPrimeRegisteredTransitionType Entry);
	void RegisterTransitionWrapper(FFluxPrimeRegisteredTransitionWrapperType Entry);

	/** Registers one domain descriptor. Conflicting owners for a domain are errors. */
	FDelegateHandle RegisterDomain(FFluxPrimeDomainDescriptor Descriptor);

	/** Removes every domain/state/transition/wrapper registered by OwnerModule. */
	void UnregisterOwner(FName OwnerModule);

	const FFluxPrimeDomainDescriptor* FindDomain(FName Domain) const;
	const TArray<FFluxPrimeDomainDescriptor>& GetDomains() const { return Domains; }

	/** First wrapper marked default for the domain, or nullptr. */
	UScriptStruct* GetDefaultTransitionWrapper(FName Domain) const;

	/** Increments whenever registrations change; editors cache it to invalidate previews. */
	uint64 GetRevision() const { return Revision; }

	bool IsStateRegistered(const FName DomainName, const UScriptStruct* Type) const;

	TArray<UScriptStruct*> GetRegisteredStateStructs(const FName DomainName) const;
	TArray<UScriptStruct*> GetRegisteredTransitionStructs(const FName DomainName) const;
	TArray<UScriptStruct*> GetRegisteredTransitionWrapperStructs(const FName DomainName) const;

	/** Runtime lookups ignore the domain; an asset decides which struct it holds. */
	const FFluxPrimeRegisteredStateType* FindState(const UScriptStruct* Type) const;
	const FFluxPrimeRegisteredTransitionType* FindTransition(const UScriptStruct* Type) const;
	const FFluxPrimeRegisteredTransitionWrapperType* FindTransitionWrapper(const UScriptStruct* Type) const;

	const TArray<FFluxPrimeRegisteredStateType>& GetStateTypes() const { return StateTypes; }
	const TArray<FFluxPrimeRegisteredTransitionType>& GetTransitionTypes() const { return TransitionTypes; }
	const TArray<FFluxPrimeRegisteredTransitionWrapperType>& GetWrapperTypes() const { return WrapperTypes; }

private:
	bool AcceptsNeutralStates(const FName DomainName) const;

	TArray<FFluxPrimeRegisteredStateType> StateTypes;
	TArray<FFluxPrimeRegisteredTransitionType> TransitionTypes;
	TArray<FFluxPrimeRegisteredTransitionWrapperType> WrapperTypes;
	TArray<FFluxPrimeDomainDescriptor> Domains;
	TMap<FName, FDelegateHandle> DomainHandles;
	uint64 Revision = 0;
};

template<typename T>
struct TFluxPrimeStateRegistrar
{
	explicit TFluxPrimeStateRegistrar(const FName DomainName, const FFluxPrimeStateInitFn Init = nullptr,
		const FName OwnerModule = NAME_None)
	{
		FFluxPrimeRegisteredStateType Entry;
		Entry.OwnerModule = OwnerModule;
		Entry.DomainName = DomainName;
		Entry.GetStruct = &T::StaticStruct;
		Entry.Init = Init;
		Entry.Execute = [](FInstancedStruct& Data, float DeltaTime, const int32 IndexDataID,
			const int32 IndexEntity, FFluxPrimeArchetypeDataStore& DataStore)
		{
			Data.GetMutable<T>().ExecuteState(DeltaTime, IndexDataID, IndexEntity, DataStore);
		};
		FFluxPrimeStateMachineRegistry::Get().RegisterState(Entry);
	}
};

template<typename T>
struct TFluxPrimeTransitionRegistrar
{
	explicit TFluxPrimeTransitionRegistrar(const FName DomainName, const FFluxPrimeTransitionInitFn Init = nullptr,
		const FName OwnerModule = NAME_None)
	{
		FFluxPrimeRegisteredTransitionType Entry;
		Entry.OwnerModule = OwnerModule;
		Entry.DomainName = DomainName;
		Entry.GetStruct = &T::StaticStruct;
		Entry.Init = Init;
		Entry.Condition = [](FInstancedStruct& Data, const int32 IndexDataID,
			const int32 IndexEntity, FFluxPrimeArchetypeDataStore& DataStore)
		{
			return Data.GetMutable<T>().ExecuteTransition(IndexDataID, IndexEntity, DataStore);
		};
		FFluxPrimeStateMachineRegistry::Get().RegisterTransition(Entry);
	}
};

template<typename T>
struct TFluxPrimeTransitionWrapperRegistrar
{
	explicit TFluxPrimeTransitionWrapperRegistrar(const FName DomainName,
		const FFluxPrimeTransitionWrapperInitFn Init = nullptr, const FName OwnerModule = NAME_None,
		const bool bDefaultWrapper = false)
	{
		FFluxPrimeRegisteredTransitionWrapperType Entry;
		Entry.OwnerModule = OwnerModule;
		Entry.DomainName = DomainName;
		Entry.GetStruct = &T::StaticStruct;
		Entry.Init = Init;
		Entry.bDefaultWrapper = bDefaultWrapper;
		Entry.Execute = [](FInstancedStruct& Data, int8& CurrentState, const int32 IndexDataID,
			const int32 IndexEntity, FFluxPrimeArchetypeDataStore& DataStore)
		{
			Data.GetMutable<T>().ExecuteStateTransition(CurrentState, IndexDataID, IndexEntity, DataStore);
		};
		FFluxPrimeStateMachineRegistry::Get().RegisterTransitionWrapper(Entry);
	}
};

#ifdef UE_MODULE_NAME
	#define FLUXPRIME_DEFAULT_OWNER_MODULE FName(TEXT(UE_MODULE_NAME))
#else
	#define FLUXPRIME_DEFAULT_OWNER_MODULE NAME_None
#endif

/** Registers a state that needs no initialization pass. */
#define FLUXPRIME_REGISTER_STATE(Domain, TypeName) \
	static TFluxPrimeStateRegistrar<TypeName> GRegisterState##TypeName( \
		FName(TEXT(#Domain)), nullptr, FLUXPRIME_DEFAULT_OWNER_MODULE);

/** Registers a state whose Initialized() needs the init context. */
#define FLUXPRIME_REGISTER_STATE_INIT(Domain, TypeName, InitFn) \
	static TFluxPrimeStateRegistrar<TypeName> GRegisterState##TypeName( \
		FName(TEXT(#Domain)), InitFn, FLUXPRIME_DEFAULT_OWNER_MODULE);

/** Registers a transition condition that needs no per-archetype initialization. */
#define FLUXPRIME_REGISTER_TRANSITION(Domain, TypeName) \
	static TFluxPrimeTransitionRegistrar<TypeName> GRegisterTransition##TypeName( \
		FName(TEXT(#Domain)), nullptr, FLUXPRIME_DEFAULT_OWNER_MODULE);

/** Registers a transition condition whose Initialized() caches datastore ids. */
#define FLUXPRIME_REGISTER_TRANSITION_INIT(Domain, TypeName, InitFn) \
	static TFluxPrimeTransitionRegistrar<TypeName> GRegisterTransition##TypeName( \
		FName(TEXT(#Domain)), InitFn, FLUXPRIME_DEFAULT_OWNER_MODULE);

/** Registers the wrapper struct stored in FFluxPrimeStateDataEditor::Transition. */
#define FLUXPRIME_REGISTER_TRANSITION_WRAPPER(Domain, TypeName) \
	static TFluxPrimeTransitionWrapperRegistrar<TypeName> GRegisterTransitionWrapper##TypeName( \
		FName(TEXT(#Domain)), nullptr, FLUXPRIME_DEFAULT_OWNER_MODULE);

#define FLUXPRIME_REGISTER_TRANSITION_WRAPPER_INIT(Domain, TypeName, InitFn) \
	static TFluxPrimeTransitionWrapperRegistrar<TypeName> GRegisterTransitionWrapper##TypeName( \
		FName(TEXT(#Domain)), InitFn, FLUXPRIME_DEFAULT_OWNER_MODULE);

/** Registers the domain's default transition wrapper (used when no explicit wrapper is set). */
#define FLUXPRIME_REGISTER_TRANSITION_WRAPPER_DEFAULT(Domain, TypeName, InitFn) \
	static TFluxPrimeTransitionWrapperRegistrar<TypeName> GRegisterTransitionWrapper##TypeName( \
		FName(TEXT(#Domain)), InitFn, FLUXPRIME_DEFAULT_OWNER_MODULE, true);

/**
 * Owner-scoped variants. The owner module name is stored on the registration so
 * UnregisterOwner can remove exactly that provider's entries.
 */
#define FLUXPRIME_REGISTER_STATE_OWNED(Owner, Domain, TypeName) \
	static TFluxPrimeStateRegistrar<TypeName> GRegisterState##TypeName(FName(TEXT(#Domain)), nullptr, FName(TEXT(#Owner)));

#define FLUXPRIME_REGISTER_STATE_INIT_OWNED(Owner, Domain, TypeName, InitFn) \
	static TFluxPrimeStateRegistrar<TypeName> GRegisterState##TypeName(FName(TEXT(#Domain)), InitFn, FName(TEXT(#Owner)));

#define FLUXPRIME_REGISTER_TRANSITION_OWNED(Owner, Domain, TypeName) \
	static TFluxPrimeTransitionRegistrar<TypeName> GRegisterTransition##TypeName(FName(TEXT(#Domain)), nullptr, FName(TEXT(#Owner)));

#define FLUXPRIME_REGISTER_TRANSITION_INIT_OWNED(Owner, Domain, TypeName, InitFn) \
	static TFluxPrimeTransitionRegistrar<TypeName> GRegisterTransition##TypeName(FName(TEXT(#Domain)), InitFn, FName(TEXT(#Owner)));

#define FLUXPRIME_REGISTER_TRANSITION_WRAPPER_OWNED(Owner, Domain, TypeName) \
	static TFluxPrimeTransitionWrapperRegistrar<TypeName> GRegisterTransitionWrapper##TypeName(FName(TEXT(#Domain)), nullptr, FName(TEXT(#Owner)));

#define FLUXPRIME_REGISTER_TRANSITION_WRAPPER_INIT_OWNED(Owner, Domain, TypeName, InitFn) \
	static TFluxPrimeTransitionWrapperRegistrar<TypeName> GRegisterTransitionWrapper##TypeName(FName(TEXT(#Domain)), InitFn, FName(TEXT(#Owner)));

#define FLUXPRIME_REGISTER_TRANSITION_WRAPPER_DEFAULT_OWNED(Owner, Domain, TypeName, InitFn) \
	static TFluxPrimeTransitionWrapperRegistrar<TypeName> GRegisterTransitionWrapper##TypeName( \
		FName(TEXT(#Domain)), InitFn, FName(TEXT(#Owner)), true);
