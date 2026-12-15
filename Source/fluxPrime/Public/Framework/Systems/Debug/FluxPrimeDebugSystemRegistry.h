#pragma once
#include "Framework/Systems/Debug/FluxPrimeBaseDebugSystem.h"
#include "StructUtils/InstancedStruct.h"

using FFluxPrimeDebugInitFn = void(*)(FInstancedStruct&, const FFluxPrimeDebugInitContext&);
using FFluxPrimeDebugExecuteFn = void(*)(const FInstancedStruct&, const FFluxPrimeDebugExecuteContext&, FFluxPrimeDebugFrame&);
struct FFluxPrimeDebugThunks
{
	FFluxPrimeDebugInitFn Init = nullptr;
	FFluxPrimeDebugExecuteFn Execute = nullptr;
};

#if !UE_BUILD_SHIPPING
class FLUXPRIME_API FFluxPrimeDebugSystemRegistry
{
public:
	using FTypeGetter = UScriptStruct*(*)();

	static FFluxPrimeDebugSystemRegistry& Get();

	void Register(FTypeGetter Type, FFluxPrimeDebugInitFn Init, FFluxPrimeDebugExecuteFn Execute, FName OwnerModule = NAME_None);
	void UnregisterOwner(FName OwnerModule);
	const FFluxPrimeDebugThunks* Find(const UScriptStruct* Type) const;
	FName FindOwner(const UScriptStruct* Type) const;
	int32 Num() const { return Registrations.Num(); }

private:
	struct FRegistration
	{
		FName OwnerModule;
		FTypeGetter Type = nullptr;
		FFluxPrimeDebugThunks Thunks;
	};

	TArray<FRegistration> Registrations;
};

template<typename T>
struct TFluxPrimeDebugRegistrar
{
	explicit TFluxPrimeDebugRegistrar(const FName OwnerModule = NAME_None)
	{
		// Resolve reflected types only after module initialization, not during static construction.
		FFluxPrimeDebugSystemRegistry::Get().Register(&T::StaticStruct,
			[](FInstancedStruct& Data, const FFluxPrimeDebugInitContext& Context) { Data.GetMutable<T>().Initialized(Context); },
			[](const FInstancedStruct& Data, const FFluxPrimeDebugExecuteContext& Context, FFluxPrimeDebugFrame& Frame) { Data.Get<T>().ExecuteDebug(Context, Frame); },
			OwnerModule);
	}
};

#ifdef UE_MODULE_NAME
	#define FLUXPRIME_REGISTER_DEBUG_SYSTEM(TypeName) \
		static TFluxPrimeDebugRegistrar<TypeName> GRegisterDebug##TypeName(FName(TEXT(UE_MODULE_NAME)));
#else
	#define FLUXPRIME_REGISTER_DEBUG_SYSTEM(TypeName) \
		static TFluxPrimeDebugRegistrar<TypeName> GRegisterDebug##TypeName(NAME_None);
#endif

#define FLUXPRIME_REGISTER_DEBUG_SYSTEM_OWNED(Owner, TypeName) \
	static TFluxPrimeDebugRegistrar<TypeName> GRegisterDebug##TypeName(FName(TEXT(#Owner)));
#else
#define FLUXPRIME_REGISTER_DEBUG_SYSTEM(TypeName)
#define FLUXPRIME_REGISTER_DEBUG_SYSTEM_OWNED(Owner, TypeName)
#endif
