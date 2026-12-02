#pragma once

#include "CoreMinimal.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "StructUtils/InstancedStruct.h"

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
};

struct FLUXPRIME_API FFluxPrimeTransitionInitContext
{
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;

	/** Resolves a state tag to the global state id used by the runtime executors. */
	TFunction<int32(FGameplayTag)> GetStateID;
};

using FFluxPrimeStateInitFn = void (*)(FInstancedStruct&, const FFluxPrimeStateInitContext&);
using FFluxPrimeStateExecuteFn = void (*)(FInstancedStruct&, float, const int32, const int32, FFluxPrimeArchetypeDataStore&);
using FFluxPrimeTransitionInitFn = void (*)(FInstancedStruct&, TArray<FFluxPrimeArchetypeDataStore>&);
using FFluxPrimeTransitionConditionFn = bool (*)(FInstancedStruct&, const int32, const int32, FFluxPrimeArchetypeDataStore&);
using FFluxPrimeTransitionExecuteFn = void (*)(FInstancedStruct&, int8&, const int32, const int32, FFluxPrimeArchetypeDataStore&);
using FFluxPrimeTransitionWrapperInitFn = void (*)(FInstancedStruct&, const FFluxPrimeTransitionInitContext&);

struct FFluxPrimeRegisteredStateType
{
	FName DomainName;
	UScriptStruct* (*GetStruct)() = nullptr;
	FFluxPrimeStateInitFn Init = nullptr;
	FFluxPrimeStateExecuteFn Execute = nullptr;
};

/** One condition struct (BaseStruct FluxPrimeBaseTransition) inside a state's transition wrapper. */
struct FFluxPrimeRegisteredTransitionType
{
	FName DomainName;
	UScriptStruct* (*GetStruct)() = nullptr;
	FFluxPrimeTransitionInitFn Init = nullptr;
	FFluxPrimeTransitionConditionFn Condition = nullptr;
};

/** One wrapper struct (BaseStruct FluxPrimeBaseStateTransition) that owns a state's fragments. */
struct FFluxPrimeRegisteredTransitionWrapperType
{
	FName DomainName;
	UScriptStruct* (*GetStruct)() = nullptr;
	FFluxPrimeTransitionWrapperInitFn Init = nullptr;
	FFluxPrimeTransitionExecuteFn Execute = nullptr;
};

class FLUXPRIME_API FFluxPrimeStateMachineRegistry
{
public:
	static FFluxPrimeStateMachineRegistry& Get();

	void RegisterState(FFluxPrimeRegisteredStateType Entry);
	void RegisterTransition(FFluxPrimeRegisteredTransitionType Entry);
	void RegisterTransitionWrapper(FFluxPrimeRegisteredTransitionWrapperType Entry);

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
	TArray<FFluxPrimeRegisteredStateType> StateTypes;
	TArray<FFluxPrimeRegisteredTransitionType> TransitionTypes;
	TArray<FFluxPrimeRegisteredTransitionWrapperType> WrapperTypes;
};

template<typename T>
struct TFluxPrimeStateRegistrar
{
	explicit TFluxPrimeStateRegistrar(const FName DomainName, const FFluxPrimeStateInitFn Init = nullptr)
	{
		FFluxPrimeRegisteredStateType Entry;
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
	explicit TFluxPrimeTransitionRegistrar(const FName DomainName, const FFluxPrimeTransitionInitFn Init = nullptr)
	{
		FFluxPrimeRegisteredTransitionType Entry;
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
		const FFluxPrimeTransitionWrapperInitFn Init = nullptr)
	{
		FFluxPrimeRegisteredTransitionWrapperType Entry;
		Entry.DomainName = DomainName;
		Entry.GetStruct = &T::StaticStruct;
		Entry.Init = Init;
		Entry.Execute = [](FInstancedStruct& Data, int8& CurrentState, const int32 IndexDataID,
			const int32 IndexEntity, FFluxPrimeArchetypeDataStore& DataStore)
		{
			Data.GetMutable<T>().ExecuteStateTransition(CurrentState, IndexDataID, IndexEntity, DataStore);
		};
		FFluxPrimeStateMachineRegistry::Get().RegisterTransitionWrapper(Entry);
	}
};

/** Registers a state that needs no initialization pass. */
#define FLUXPRIME_REGISTER_STATE(Domain, TypeName) \
	static TFluxPrimeStateRegistrar<TypeName> GRegisterState##TypeName(FName(TEXT(#Domain)), nullptr);

/** Registers a state whose Initialized() needs the init context. */
#define FLUXPRIME_REGISTER_STATE_INIT(Domain, TypeName, InitFn) \
	static TFluxPrimeStateRegistrar<TypeName> GRegisterState##TypeName(FName(TEXT(#Domain)), InitFn);

/** Registers a transition condition that needs no per-archetype initialization. */
#define FLUXPRIME_REGISTER_TRANSITION(Domain, TypeName) \
	static TFluxPrimeTransitionRegistrar<TypeName> GRegisterTransition##TypeName(FName(TEXT(#Domain)), nullptr);

/** Registers a transition condition whose Initialized() caches datastore ids. */
#define FLUXPRIME_REGISTER_TRANSITION_INIT(Domain, TypeName, InitFn) \
	static TFluxPrimeTransitionRegistrar<TypeName> GRegisterTransition##TypeName(FName(TEXT(#Domain)), InitFn);

/** Registers the wrapper struct stored in FFluxPrimeStateDataEditor::Transition. */
#define FLUXPRIME_REGISTER_TRANSITION_WRAPPER(Domain, TypeName) \
	static TFluxPrimeTransitionWrapperRegistrar<TypeName> GRegisterTransitionWrapper##TypeName(FName(TEXT(#Domain)), nullptr);

#define FLUXPRIME_REGISTER_TRANSITION_WRAPPER_INIT(Domain, TypeName, InitFn) \
	static TFluxPrimeTransitionWrapperRegistrar<TypeName> GRegisterTransitionWrapper##TypeName(FName(TEXT(#Domain)), InitFn);
