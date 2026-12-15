#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"

#include "fluxPrime.h"

namespace
{
	/**
	 * Compares registrations without invoking GetStruct().
	 *
	 * Registration runs during DLL static initialization, before the UObject
	 * system is ready. Calling T::StaticStruct() there fails DllMain. Each
	 * template instantiation has a unique StaticStruct getter, so comparing the
	 * function pointers identifies the type without touching reflection.
	 */
	template <typename TEntry>
	bool IsSameRegistration(const TEntry& Entry, const FName DomainName, const TEntry& Other)
	{
		return Entry.DomainName == DomainName && Entry.GetStruct == Other.GetStruct;
	}

	template <typename TEntry>
	TArray<UScriptStruct*> CollectRegisteredStructs(const TArray<TEntry>& Entries, const FName DomainName,
		const bool bIncludeNeutral)
	{
		TArray<UScriptStruct*> Structs;
		for (const TEntry& Entry : Entries)
		{
			if (Entry.DomainName == DomainName && Entry.GetStruct)
			{
				if (UScriptStruct* Struct = Entry.GetStruct())
				{
					Structs.AddUnique(Struct);
				}
			}
		}

		if (bIncludeNeutral)
		{
			for (const TEntry& Entry : Entries)
			{
				if (Entry.DomainName.IsNone() && Entry.GetStruct)
				{
					if (UScriptStruct* Struct = Entry.GetStruct())
					{
						Structs.AddUnique(Struct);
					}
				}
			}
		}

		return Structs;
	}
}

FFluxPrimeStateMachineRegistry& FFluxPrimeStateMachineRegistry::Get()
{
	static FFluxPrimeStateMachineRegistry Registry;
	return Registry;
}

void FFluxPrimeStateMachineRegistry::RegisterState(FFluxPrimeRegisteredStateType Entry)
{
	for (const FFluxPrimeRegisteredStateType& Existing : StateTypes)
	{
		if (!IsSameRegistration(Existing, Entry.DomainName, Entry))
		{
			continue;
		}

		if (Existing.OwnerModule == Entry.OwnerModule)
		{
			// Idempotent re-registration by the same owner.
			return;
		}

		UE_LOG(LogFluxPrime, Error,
			TEXT("State registration conflict in domain '%s': already owned by '%s'; '%s' was rejected."),
			*Entry.DomainName.ToString(), *Existing.OwnerModule.ToString(),
			*Entry.OwnerModule.ToString());
		return;
	}

	StateTypes.Add(MoveTemp(Entry));
	++Revision;
}

void FFluxPrimeStateMachineRegistry::RegisterTransition(FFluxPrimeRegisteredTransitionType Entry)
{
	for (const FFluxPrimeRegisteredTransitionType& Existing : TransitionTypes)
	{
		if (!IsSameRegistration(Existing, Entry.DomainName, Entry))
		{
			continue;
		}

		if (Existing.OwnerModule == Entry.OwnerModule)
		{
			return;
		}

		UE_LOG(LogFluxPrime, Error,
			TEXT("Transition registration conflict in domain '%s': already owned by '%s'; '%s' was rejected."),
			*Entry.DomainName.ToString(), *Existing.OwnerModule.ToString(),
			*Entry.OwnerModule.ToString());
		return;
	}

	TransitionTypes.Add(MoveTemp(Entry));
	++Revision;
}

void FFluxPrimeStateMachineRegistry::RegisterTransitionWrapper(
	FFluxPrimeRegisteredTransitionWrapperType Entry)
{
	for (const FFluxPrimeRegisteredTransitionWrapperType& Existing : WrapperTypes)
	{
		if (!IsSameRegistration(Existing, Entry.DomainName, Entry))
		{
			continue;
		}

		if (Existing.OwnerModule == Entry.OwnerModule)
		{
			return;
		}

		UE_LOG(LogFluxPrime, Error,
			TEXT("Transition wrapper registration conflict in domain '%s': already owned by '%s'; '%s' was rejected."),
			*Entry.DomainName.ToString(), *Existing.OwnerModule.ToString(),
			*Entry.OwnerModule.ToString());
		return;
	}

	if (Entry.bDefaultWrapper)
	{
		for (const FFluxPrimeRegisteredTransitionWrapperType& Existing : WrapperTypes)
		{
			if (Existing.DomainName == Entry.DomainName && Existing.bDefaultWrapper)
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Domain '%s' already declares a default transition wrapper; '%s' was rejected."),
					*Entry.DomainName.ToString(), *Entry.OwnerModule.ToString());
				return;
			}
		}
	}

	WrapperTypes.Add(MoveTemp(Entry));
	++Revision;
}

FDelegateHandle FFluxPrimeStateMachineRegistry::RegisterDomain(FFluxPrimeDomainDescriptor Descriptor)
{
	if (Descriptor.Domain.IsNone())
	{
		UE_LOG(LogFluxPrime, Error, TEXT("Domain registration rejected: empty domain name."));
		return FDelegateHandle();
	}

	for (FFluxPrimeDomainDescriptor& Existing : Domains)
	{
		if (Existing.Domain != Descriptor.Domain) continue;

		if (Existing.OwnerModule != Descriptor.OwnerModule)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Domain registration conflict: '%s' is already owned by '%s'; '%s' was rejected."),
				*Descriptor.Domain.ToString(), *Existing.OwnerModule.ToString(),
				*Descriptor.OwnerModule.ToString());
			return FDelegateHandle();
		}

		// Idempotent update by the same owner.
		Existing = MoveTemp(Descriptor);
		++Revision;
		if (const FDelegateHandle* Handle = DomainHandles.Find(Existing.Domain))
		{
			return *Handle;
		}
		break;
	}

	const FDelegateHandle Handle(FDelegateHandle::EGenerateNewHandleType::GenerateNewHandle);
	DomainHandles.Add(Descriptor.Domain, Handle);
	Domains.Add(MoveTemp(Descriptor));
	++Revision;
	return Handle;
}

void FFluxPrimeStateMachineRegistry::UnregisterOwner(const FName OwnerModule)
{
	if (OwnerModule.IsNone())
	{
		// Legacy core-lifetime providers are never removed.
		return;
	}

	bool bChanged = false;

	const int32 StatesBefore = StateTypes.Num();
	StateTypes.RemoveAll([OwnerModule](const FFluxPrimeRegisteredStateType& Entry)
	{
		return Entry.OwnerModule == OwnerModule;
	});
	bChanged |= StatesBefore != StateTypes.Num();

	const int32 TransitionsBefore = TransitionTypes.Num();
	TransitionTypes.RemoveAll([OwnerModule](const FFluxPrimeRegisteredTransitionType& Entry)
	{
		return Entry.OwnerModule == OwnerModule;
	});
	bChanged |= TransitionsBefore != TransitionTypes.Num();

	const int32 WrappersBefore = WrapperTypes.Num();
	WrapperTypes.RemoveAll([OwnerModule](const FFluxPrimeRegisteredTransitionWrapperType& Entry)
	{
		return Entry.OwnerModule == OwnerModule;
	});
	bChanged |= WrappersBefore != WrapperTypes.Num();

	const int32 DomainsBefore = Domains.Num();
	for (int32 Index = Domains.Num() - 1; Index >= 0; --Index)
	{
		if (Domains[Index].OwnerModule == OwnerModule)
		{
			DomainHandles.Remove(Domains[Index].Domain);
			Domains.RemoveAt(Index);
		}
	}
	bChanged |= DomainsBefore != Domains.Num();

	if (bChanged)
	{
		++Revision;
	}
}

const FFluxPrimeDomainDescriptor* FFluxPrimeStateMachineRegistry::FindDomain(const FName Domain) const
{
	for (const FFluxPrimeDomainDescriptor& Descriptor : Domains)
	{
		if (Descriptor.Domain == Domain) return &Descriptor;
	}
	return nullptr;
}

bool FFluxPrimeStateMachineRegistry::AcceptsNeutralStates(const FName DomainName) const
{
	if (DomainName.IsNone())
	{
		return true;
	}

	const FFluxPrimeDomainDescriptor* Descriptor = FindDomain(DomainName);
	return Descriptor != nullptr && Descriptor->bAcceptsNeutralStates;
}

UScriptStruct* FFluxPrimeStateMachineRegistry::GetDefaultTransitionWrapper(const FName Domain) const
{
	for (const FFluxPrimeRegisteredTransitionWrapperType& Entry : WrapperTypes)
	{
		if (Entry.DomainName == Domain && Entry.bDefaultWrapper && Entry.GetStruct)
		{
			return Entry.GetStruct();
		}
	}

	if (!Domain.IsNone() && AcceptsNeutralStates(Domain))
	{
		for (const FFluxPrimeRegisteredTransitionWrapperType& Entry : WrapperTypes)
		{
			if (Entry.DomainName.IsNone() && Entry.bDefaultWrapper && Entry.GetStruct)
			{
				return Entry.GetStruct();
			}
		}
	}

	return nullptr;
}

bool FFluxPrimeStateMachineRegistry::IsStateRegistered(const FName DomainName, const UScriptStruct* Type) const
{
	if (!Type)
	{
		return false;
	}

	const bool bIncludeNeutral = !DomainName.IsNone() && AcceptsNeutralStates(DomainName);
	for (const FFluxPrimeRegisteredStateType& Entry : StateTypes)
	{
		if ((Entry.DomainName == DomainName || (bIncludeNeutral && Entry.DomainName.IsNone())) &&
			Entry.GetStruct && Entry.GetStruct() == Type)
		{
			return true;
		}
	}
	return false;
}

TArray<UScriptStruct*> FFluxPrimeStateMachineRegistry::GetRegisteredStateStructs(const FName DomainName) const
{
	const bool bIncludeNeutral = !DomainName.IsNone() && AcceptsNeutralStates(DomainName);
	return CollectRegisteredStructs(StateTypes, DomainName, bIncludeNeutral);
}

TArray<UScriptStruct*> FFluxPrimeStateMachineRegistry::GetRegisteredTransitionStructs(const FName DomainName) const
{
	const bool bIncludeNeutral = !DomainName.IsNone() && AcceptsNeutralStates(DomainName);
	return CollectRegisteredStructs(TransitionTypes, DomainName, bIncludeNeutral);
}

TArray<UScriptStruct*> FFluxPrimeStateMachineRegistry::GetRegisteredTransitionWrapperStructs(const FName DomainName) const
{
	const bool bIncludeNeutral = !DomainName.IsNone() && AcceptsNeutralStates(DomainName);
	return CollectRegisteredStructs(WrapperTypes, DomainName, bIncludeNeutral);
}

const FFluxPrimeRegisteredStateType* FFluxPrimeStateMachineRegistry::FindState(const UScriptStruct* Type) const
{
	if (!Type) return nullptr;
	for (const FFluxPrimeRegisteredStateType& Entry : StateTypes)
	{
		if (Entry.GetStruct && Entry.GetStruct() == Type) return &Entry;
	}
	return nullptr;
}

const FFluxPrimeRegisteredTransitionType* FFluxPrimeStateMachineRegistry::FindTransition(const UScriptStruct* Type) const
{
	if (!Type) return nullptr;
	for (const FFluxPrimeRegisteredTransitionType& Entry : TransitionTypes)
	{
		if (Entry.GetStruct && Entry.GetStruct() == Type) return &Entry;
	}
	return nullptr;
}

const FFluxPrimeRegisteredTransitionWrapperType* FFluxPrimeStateMachineRegistry::FindTransitionWrapper(
	const UScriptStruct* Type) const
{
	if (!Type) return nullptr;
	for (const FFluxPrimeRegisteredTransitionWrapperType& Entry : WrapperTypes)
	{
		if (Entry.GetStruct && Entry.GetStruct() == Type) return &Entry;
	}
	return nullptr;
}
