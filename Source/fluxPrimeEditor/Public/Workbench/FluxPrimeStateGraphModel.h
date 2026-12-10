#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"

class UFluxPrimeStateConfiguration;
struct FFluxPrimeStateDataEditor;
struct FFluxPrimeTransitionFragment;
struct FFluxPrimeBaseStateTransition;

/**
 * Mutation surface for the state machine graph.
 *
 * Slate-free on purpose: the panel is a view, every rule (duplicate tags, unregistered structs,
 * PIE read-only, wrapper creation) lives here so it can be tested headless.
 *
 * Edge identity is (StateIndex, FragmentIndex): fragments belong to a state's transition wrapper,
 * and the same tag pair can legitimately appear under more than one state.
 */
struct FLUXPRIMEEDITOR_API FFluxPrimeStateGraphModel
{
	FFluxPrimeStateGraphModel(UFluxPrimeStateConfiguration* InIdentity, FName InDomainName);

	UFluxPrimeStateConfiguration* GetIdentity() const { return Identity; }
	FName GetDomainName() const { return DomainName; }

	/** PIE and missing assets both read as read-only. */
	void SetReadOnly(bool bInReadOnly) { bReadOnly = bInReadOnly; }
	bool IsReadOnly() const { return bReadOnly || Identity == nullptr; }

	int32 NumStates() const;
	const FFluxPrimeStateDataEditor* GetState(int32 StateIndex) const;
	int32 FindStateIndex(const FGameplayTag& StateTag) const;

	int32 AddState(const FGameplayTag& StateTag, const UScriptStruct* StateType, FString& OutError);
	bool RemoveState(int32 StateIndex, FString& OutError);

	int32 NumTransitions(int32 StateIndex) const;
	const FFluxPrimeTransitionFragment* GetTransition(int32 StateIndex, int32 FragmentIndex) const;
	const FFluxPrimeBaseStateTransition* GetTransitionWrapper(int32 StateIndex) const;

	int32 AddTransition(int32 StateIndex, const FGameplayTag& FromStateTag, const FGameplayTag& ToStateTag,
		const UScriptStruct* ConditionType, FString& OutError);
	bool RemoveTransition(int32 StateIndex, int32 FragmentIndex, FString& OutError);
	bool RetypeTransition(int32 StateIndex, int32 FragmentIndex, const UScriptStruct* ConditionType, FString& OutError);
	bool MoveTransitionPriority(int32 StateIndex, int32 FragmentIndex, int32 Offset, FString& OutError);

	/** Picker filter: a type is offerable only when the domain registered it. */
	static bool IsStateTypeSupported(const FName DomainName, const UScriptStruct* Type);
	static bool IsConditionTypeSupported(const FName DomainName, const UScriptStruct* Type);

private:
	bool CanMutate(FString& OutError) const;
	FFluxPrimeBaseStateTransition* GetMutableWrapper(int32 StateIndex) const;
	bool EnsureTransitionWrapper(int32 StateIndex, FString& OutError);

	UFluxPrimeStateConfiguration* Identity = nullptr;
	FName DomainName;
	bool bReadOnly = false;
};
