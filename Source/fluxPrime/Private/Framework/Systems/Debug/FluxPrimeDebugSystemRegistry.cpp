#include "Framework/Systems/Debug/FluxPrimeDebugSystemRegistry.h"

#include "fluxPrime.h"

#if !UE_BUILD_SHIPPING
FFluxPrimeDebugSystemRegistry& FFluxPrimeDebugSystemRegistry::Get()
{
	static FFluxPrimeDebugSystemRegistry Registry;
	return Registry;
}

void FFluxPrimeDebugSystemRegistry::Register(
	const FTypeGetter Type,
	const FFluxPrimeDebugInitFn Init,
	const FFluxPrimeDebugExecuteFn Execute,
	const FName OwnerModule)
{
	if (!Type)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("Debug system registration rejected: null type getter from owner '%s'."),
			*OwnerModule.ToString());
		return;
	}

	// Compare function pointers instead of invoking Type(): registration runs during DLL static init before UObject is ready.
	for (const FRegistration& Existing : Registrations)
	{
		if (Existing.Type != Type)
		{
			continue;
		}

		if (Existing.OwnerModule == OwnerModule)
		{
			// Idempotent re-registration by the same owner.
			return;
		}

		UE_LOG(LogFluxPrime, Error,
			TEXT("Debug system registration conflict: already owned by '%s'; '%s' was rejected."),
			*Existing.OwnerModule.ToString(),
			*OwnerModule.ToString());
		return;
	}

	Registrations.Add({OwnerModule, Type, {Init, Execute}});
}

void FFluxPrimeDebugSystemRegistry::UnregisterOwner(const FName OwnerModule)
{
	if (OwnerModule.IsNone())
	{
		// Legacy core-lifetime providers are never removed.
		return;
	}

	Registrations.RemoveAll([OwnerModule](const FRegistration& Registration)
	{
		return Registration.OwnerModule == OwnerModule;
	});
}

const FFluxPrimeDebugThunks* FFluxPrimeDebugSystemRegistry::Find(const UScriptStruct* Type) const
{
	if (!Type)
	{
		return nullptr;
	}

	for (const FRegistration& Registration : Registrations)
	{
		if (Registration.Type && Registration.Type() == Type)
		{
			return &Registration.Thunks;
		}
	}

	return nullptr;
}

FName FFluxPrimeDebugSystemRegistry::FindOwner(const UScriptStruct* Type) const
{
	if (!Type)
	{
		return NAME_None;
	}

	for (const FRegistration& Registration : Registrations)
	{
		if (Registration.Type && Registration.Type() == Type)
		{
			return Registration.OwnerModule;
		}
	}

	return NAME_None;
}
#endif
