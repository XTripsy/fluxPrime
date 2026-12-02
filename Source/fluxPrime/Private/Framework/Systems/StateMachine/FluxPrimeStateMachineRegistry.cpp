#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"

FFluxPrimeStateMachineRegistry& FFluxPrimeStateMachineRegistry::Get()
{
	static FFluxPrimeStateMachineRegistry Registry;
	return Registry;
}

void FFluxPrimeStateMachineRegistry::RegisterState(FFluxPrimeRegisteredStateType Entry)
{
	StateTypes.Add(MoveTemp(Entry));
}

void FFluxPrimeStateMachineRegistry::RegisterTransition(FFluxPrimeRegisteredTransitionType Entry)
{
	TransitionTypes.Add(MoveTemp(Entry));
}

void FFluxPrimeStateMachineRegistry::RegisterTransitionWrapper(FFluxPrimeRegisteredTransitionWrapperType Entry)
{
	WrapperTypes.Add(MoveTemp(Entry));
}

bool FFluxPrimeStateMachineRegistry::IsStateRegistered(const FName DomainName, const UScriptStruct* Type) const
{
	if (!Type) return false;
	for (const FFluxPrimeRegisteredStateType& Entry : StateTypes)
	{
		if (Entry.DomainName == DomainName && Entry.GetStruct() == Type) return true;
	}
	return false;
}

TArray<UScriptStruct*> FFluxPrimeStateMachineRegistry::GetRegisteredStateStructs(const FName DomainName) const
{
	TArray<UScriptStruct*> Structs;
	for (const FFluxPrimeRegisteredStateType& Entry : StateTypes)
	{
		if (Entry.DomainName == DomainName && Entry.GetStruct()) Structs.Add(Entry.GetStruct());
	}
	return Structs;
}

TArray<UScriptStruct*> FFluxPrimeStateMachineRegistry::GetRegisteredTransitionStructs(const FName DomainName) const
{
	TArray<UScriptStruct*> Structs;
	for (const FFluxPrimeRegisteredTransitionType& Entry : TransitionTypes)
	{
		if (Entry.DomainName == DomainName && Entry.GetStruct()) Structs.Add(Entry.GetStruct());
	}
	return Structs;
}

TArray<UScriptStruct*> FFluxPrimeStateMachineRegistry::GetRegisteredTransitionWrapperStructs(const FName DomainName) const
{
	TArray<UScriptStruct*> Structs;
	for (const FFluxPrimeRegisteredTransitionWrapperType& Entry : WrapperTypes)
	{
		if (Entry.DomainName == DomainName && Entry.GetStruct()) Structs.Add(Entry.GetStruct());
	}
	return Structs;
}

const FFluxPrimeRegisteredStateType* FFluxPrimeStateMachineRegistry::FindState(const UScriptStruct* Type) const
{
	if (!Type) return nullptr;
	for (const FFluxPrimeRegisteredStateType& Entry : StateTypes)
	{
		if (Entry.GetStruct() == Type) return &Entry;
	}
	return nullptr;
}

const FFluxPrimeRegisteredTransitionType* FFluxPrimeStateMachineRegistry::FindTransition(const UScriptStruct* Type) const
{
	if (!Type) return nullptr;
	for (const FFluxPrimeRegisteredTransitionType& Entry : TransitionTypes)
	{
		if (Entry.GetStruct() == Type) return &Entry;
	}
	return nullptr;
}

const FFluxPrimeRegisteredTransitionWrapperType* FFluxPrimeStateMachineRegistry::FindTransitionWrapper(
	const UScriptStruct* Type) const
{
	if (!Type) return nullptr;
	for (const FFluxPrimeRegisteredTransitionWrapperType& Entry : WrapperTypes)
	{
		if (Entry.GetStruct() == Type) return &Entry;
	}
	return nullptr;
}
