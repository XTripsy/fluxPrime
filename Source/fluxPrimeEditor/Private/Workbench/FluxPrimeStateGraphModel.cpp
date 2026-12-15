#include "Workbench/FluxPrimeStateGraphModel.h"

#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "FluxPrimeStateGraphModel"

namespace
{
FString FormatDomainLabel(const FName DomainName)
{
	return DomainName.IsNone() ? TEXT("neutral") : DomainName.ToString();
}
}

FFluxPrimeStateGraphModel::FFluxPrimeStateGraphModel(UFluxPrimeStateConfiguration* InIdentity, FName InDomainName)
	: Identity(InIdentity)
	, DomainName(InDomainName)
{
}

int32 FFluxPrimeStateGraphModel::NumStates() const
{
	return Identity ? Identity->StateData.Num() : 0;
}

const FFluxPrimeStateDataEditor* FFluxPrimeStateGraphModel::GetState(int32 StateIndex) const
{
	if (!Identity || !Identity->StateData.IsValidIndex(StateIndex)) return nullptr;
	return &Identity->StateData[StateIndex];
}

int32 FFluxPrimeStateGraphModel::FindStateIndex(const FGameplayTag& StateTag) const
{
	if (!Identity) return INDEX_NONE;
	for (int32 Index = 0; Index < Identity->StateData.Num(); ++Index)
	{
		if (Identity->StateData[Index].IdentityState == StateTag) return Index;
	}
	return INDEX_NONE;
}

bool FFluxPrimeStateGraphModel::CanMutate(FString& OutError) const
{
	if (!Identity)
	{
		OutError = TEXT("No state identity is selected.");
		return false;
	}
	if (bReadOnly)
	{
		OutError = TEXT("State editing is disabled while Play In Editor is running.");
		return false;
	}
	return true;
}

bool FFluxPrimeStateGraphModel::IsStateTypeSupported(const FName DomainName, const UScriptStruct* Type)
{
	if (!Type) return false;

	// Registry::IsStateRegistered resolves NAME_None directly and includes neutral (NAME_None)
	// registrations for active domains whose descriptor allows bAcceptsNeutralStates.
	return FFluxPrimeStateMachineRegistry::Get().IsStateRegistered(DomainName, Type);
}

bool FFluxPrimeStateGraphModel::IsConditionTypeSupported(const FName DomainName, const UScriptStruct* Type)
{
	if (!Type) return false;

	// FindTransition is domain-agnostic at runtime, so filter with the domain's registered structs
	// (which include neutral NAME_None entries when DomainName is NAME_None or accepts neutral states).
	const FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();
	return Registry.FindTransition(Type) != nullptr &&
		Registry.GetRegisteredTransitionStructs(DomainName).Contains(Type);
}

int32 FFluxPrimeStateGraphModel::AddState(const FGameplayTag& StateTag, const UScriptStruct* StateType, FString& OutError)
{
	if (!CanMutate(OutError)) return INDEX_NONE;

	if (!StateTag.IsValid())
	{
		OutError = TEXT("A state needs a valid identity tag.");
		return INDEX_NONE;
	}
	if (FindStateIndex(StateTag) != INDEX_NONE)
	{
		OutError = FString::Printf(TEXT("'%s' is already authored on this identity; state tags must be unique."),
			*StateTag.ToString());
		return INDEX_NONE;
	}
	if (!IsStateTypeSupported(DomainName, StateType))
	{
		OutError = FString::Printf(TEXT("'%s' is not registered for the %s domain, so it would never execute."),
			StateType ? *StateType->GetName() : TEXT("null"), *FormatDomainLabel(DomainName));
		return INDEX_NONE;
	}
	if (Identity->StateData.Num() >= FluxPrimeMaxGlobalStateCount)
	{
		OutError = FString::Printf(TEXT("State count would exceed the int8 runtime cap of %d."),
			FluxPrimeMaxGlobalStateCount);
		return INDEX_NONE;
	}

	const FScopedTransaction Transaction(LOCTEXT("AddState", "Add State"));
	Identity->Modify();

	FFluxPrimeStateDataEditor& Added = Identity->StateData.AddDefaulted_GetRef();
	Added.IdentityState = StateTag;
	Added.State.InitializeAs(StateType);

	const int32 NewIndex = Identity->StateData.Num() - 1;
	OutError.Reset();
	return NewIndex;
}

bool FFluxPrimeStateGraphModel::RemoveState(int32 StateIndex, FString& OutError)
{
	if (!CanMutate(OutError)) return false;
	if (!Identity->StateData.IsValidIndex(StateIndex))
	{
		OutError = TEXT("State index is out of range.");
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("RemoveState", "Remove State"));
	Identity->Modify();
	Identity->StateData.RemoveAt(StateIndex);
	OutError.Reset();
	return true;
}

int32 FFluxPrimeStateGraphModel::NumTransitions(int32 StateIndex) const
{
	const FFluxPrimeBaseStateTransition* Wrapper = GetTransitionWrapper(StateIndex);
	return Wrapper ? Wrapper->GetTransitionFragments().Num() : 0;
}

const FFluxPrimeBaseStateTransition* FFluxPrimeStateGraphModel::GetTransitionWrapper(int32 StateIndex) const
{
	const FFluxPrimeStateDataEditor* State = GetState(StateIndex);
	if (!State) return nullptr;
	return State->Transition.GetPtr<FFluxPrimeBaseStateTransition>();
}

// The wrapper is stored in an FInstancedStruct, so inspect it as the concrete base type.
FFluxPrimeBaseStateTransition* FFluxPrimeStateGraphModel::GetMutableWrapper(int32 StateIndex) const
{
	if (!Identity || !Identity->StateData.IsValidIndex(StateIndex)) return nullptr;
	return Identity->StateData[StateIndex].Transition.GetMutablePtr<FFluxPrimeBaseStateTransition>();
}

const FFluxPrimeTransitionFragment* FFluxPrimeStateGraphModel::GetTransition(int32 StateIndex, int32 FragmentIndex) const
{
	const FFluxPrimeBaseStateTransition* Wrapper = GetTransitionWrapper(StateIndex);
	if (!Wrapper || !Wrapper->GetTransitionFragments().IsValidIndex(FragmentIndex)) return nullptr;
	return &Wrapper->GetTransitionFragments()[FragmentIndex];
}

bool FFluxPrimeStateGraphModel::EnsureTransitionWrapper(int32 StateIndex, FString& OutError)
{
	if (GetMutableWrapper(StateIndex)) return true;

	const FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();
	UScriptStruct* WrapperStruct = Registry.GetDefaultTransitionWrapper(DomainName);
	if (!WrapperStruct)
	{
		const TArray<UScriptStruct*> Wrappers = Registry.GetRegisteredTransitionWrapperStructs(DomainName);
		WrapperStruct = Wrappers.IsEmpty() ? nullptr : Wrappers[0];
	}

	if (!WrapperStruct)
	{
		OutError = FString::Printf(TEXT("The %s domain registers no transition wrapper, so arrows cannot be authored."),
			*FormatDomainLabel(DomainName));
		return false;
	}

	Identity->StateData[StateIndex].Transition.InitializeAs(WrapperStruct);
	return GetMutableWrapper(StateIndex) != nullptr;
}

int32 FFluxPrimeStateGraphModel::AddTransition(int32 StateIndex, const FGameplayTag& FromStateTag,
	const FGameplayTag& ToStateTag, const UScriptStruct* ConditionType, FString& OutError)
{
	if (!CanMutate(OutError)) return INDEX_NONE;
	if (!Identity->StateData.IsValidIndex(StateIndex))
	{
		OutError = TEXT("State index is out of range.");
		return INDEX_NONE;
	}
	if (!FromStateTag.IsValid() || !ToStateTag.IsValid())
	{
		OutError = TEXT("A transition needs both a from-tag and a to-tag.");
		return INDEX_NONE;
	}
	if (!IsConditionTypeSupported(DomainName, ConditionType))
	{
		OutError = FString::Printf(TEXT("'%s' is not a registered transition condition, so it would never be evaluated."),
			ConditionType ? *ConditionType->GetName() : TEXT("null"));
		return INDEX_NONE;
	}

	const FScopedTransaction Transaction(LOCTEXT("AddTransition", "Add Transition"));
	Identity->Modify();

	if (!EnsureTransitionWrapper(StateIndex, OutError)) return INDEX_NONE;

	FFluxPrimeBaseStateTransition* Wrapper = GetMutableWrapper(StateIndex);
	if (!Wrapper)
	{
		OutError = TEXT("The transition wrapper could not be created.");
		return INDEX_NONE;
	}

	FFluxPrimeTransitionFragment& Fragment = Wrapper->AddTransitionFragment();
	Fragment.FromStateTag = FromStateTag;
	Fragment.ToStateTag = ToStateTag;
	Fragment.TransitionFragment.InitializeAs(ConditionType);

	OutError.Reset();
	return Wrapper->GetTransitionFragments().Num() - 1;
}

bool FFluxPrimeStateGraphModel::RemoveTransition(int32 StateIndex, int32 FragmentIndex, FString& OutError)
{
	if (!CanMutate(OutError)) return false;

	FFluxPrimeBaseStateTransition* Wrapper = GetMutableWrapper(StateIndex);
	if (!Wrapper || !Wrapper->GetTransitionFragments().IsValidIndex(FragmentIndex))
	{
		OutError = TEXT("Transition index is out of range.");
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("RemoveTransition", "Remove Transition"));
	Identity->Modify();

	const bool bRemoved = Wrapper->RemoveTransitionFragment(FragmentIndex);
	OutError = bRemoved ? FString() : TEXT("Transition index is out of range.");
	return bRemoved;
}

bool FFluxPrimeStateGraphModel::RetypeTransition(int32 StateIndex, int32 FragmentIndex,
	const UScriptStruct* ConditionType, FString& OutError)
{
	if (!CanMutate(OutError)) return false;
	if (!IsConditionTypeSupported(DomainName, ConditionType))
	{
		OutError = FString::Printf(TEXT("'%s' is not a registered transition condition."),
			ConditionType ? *ConditionType->GetName() : TEXT("null"));
		return false;
	}

	FFluxPrimeBaseStateTransition* Wrapper = GetMutableWrapper(StateIndex);
	if (!Wrapper || !Wrapper->GetTransitionFragments().IsValidIndex(FragmentIndex))
	{
		OutError = TEXT("Transition index is out of range.");
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("RetypeTransition", "Change Transition Type"));
	Identity->Modify();

	const bool bRetyped = Wrapper->SetTransitionFragmentType(FragmentIndex, ConditionType);
	OutError = bRetyped ? FString() : TEXT("Transition index is out of range.");
	return bRetyped;
}

bool FFluxPrimeStateGraphModel::MoveTransitionPriority(int32 StateIndex, int32 FragmentIndex, int32 Offset,
	FString& OutError)
{
	if (!CanMutate(OutError)) return false;

	FFluxPrimeBaseStateTransition* Wrapper = GetMutableWrapper(StateIndex);
	if (!Wrapper || !Wrapper->GetTransitionFragments().IsValidIndex(FragmentIndex))
	{
		OutError = TEXT("Transition index is out of range.");
		return false;
	}

	if (const FFluxPrimeDomainDescriptor* Descriptor = FFluxPrimeStateMachineRegistry::Get().FindDomain(DomainName))
	{
		if (Descriptor->CanMoveTransition && !Descriptor->CanMoveTransition(*Wrapper, FragmentIndex, Offset, OutError))
		{
			return false;
		}
	}

	const FScopedTransaction Transaction(LOCTEXT("MoveTransition", "Reorder Transition"));
	Identity->Modify();

	const bool bMoved = Wrapper->MoveTransitionFragment(FragmentIndex, Offset);
	if (!bMoved) OutError = TEXT("Priority move is limited to one position at a time.");
	return bMoved;
}

#undef LOCTEXT_NAMESPACE
