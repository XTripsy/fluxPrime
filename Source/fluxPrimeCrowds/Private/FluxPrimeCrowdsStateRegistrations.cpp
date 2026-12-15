#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Data/FluxPrimeCrowdsIdentity.h"
#include "Systems/State/FluxPrimeCrowdsStateTransition.h"
#include "Systems/State/StateLogics/FluxPrimeCrowdsAbilityState.h"
#include "Systems/State/StateLogics/FluxPrimeCrowdsDeadState.h"
#include "Systems/State/StateLogics/FluxPrimeCrowdsIdleState.h"
#include "Systems/State/StateLogics/FluxPrimeCrowdsWalkState.h"
#include "Systems/State/TransitionLogics/FluxPrimeCrowdsDeadTransition.h"
#include "Systems/State/TransitionLogics/FluxPrimeCrowdsDistanceTransition.h"
#include "Systems/State/TransitionLogics/FluxPrimeCrowdsAbilityTransition.h"

/**
 * Crowds domain registrations.
 *
 * These replace the hardcoded if-chains that used to live in FFluxPrimeCrowdsStateMachineSystem and
 * FFluxPrimeCrowdsStateTransition. FFluxPrimeCrowdsAbilityTransition is intentionally absent: it
 * returns true unconditionally, so registering it would fire on the first evaluation.
 */
namespace
{
void InitializeAbilityState(FInstancedStruct& Data, const FFluxPrimeStateInitContext& Context)
{
	if (!Context.DataStores) return;
	Data.GetMutable<FFluxPrimeCrowdsAbilityState>().Initialized(*Context.DataStores, Context.MeshOrientation);
}

void InitializeDeadState(FInstancedStruct& Data, const FFluxPrimeStateInitContext& Context)
{
	if (!Context.DataStores) return;
	Data.GetMutable<FFluxPrimeCrowdsDeadState>().Initialized(*Context.DataStores);
}

void InitializeDistanceTransition(FInstancedStruct& Data, TArray<FFluxPrimeArchetypeDataStore>& DataStores)
{
	Data.GetMutable<FFluxPrimeCrowdsDistanceTransition>().Initialized(DataStores);
}

void InitializeDeadTransition(FInstancedStruct& Data, TArray<FFluxPrimeArchetypeDataStore>& DataStores)
{
	Data.GetMutable<FFluxPrimeCrowdsDeadTransition>().Initialized(DataStores);
}

void InitializeCrowdsTransitionWrapper(FInstancedStruct& Data, const FFluxPrimeTransitionInitContext& Context)
{
	if (!Context.DataStores) return;

	FFluxPrimeCrowdsStateTransitionContext WrapperContext;
	WrapperContext.GlobalStateTags = Context.GlobalStateTags;
	if (WrapperContext.GlobalStateTags.IsEmpty())
	{
		WrapperContext.getStateID = Context.GetStateID;
	}
	WrapperContext.dataStores = Context.DataStores;
	Data.GetMutable<FFluxPrimeCrowdsStateTransition>().Initialized(WrapperContext);
}

UClass* GetCrowdsDefaultIdentityClass()
{
	return UFluxPrimeCrowdsIdentity::StaticClass();
}

bool CanMoveCrowdsTransition(const FFluxPrimeBaseStateTransition& Wrapper,
	const int32 FragmentIndex, const int32 Offset, FString& OutError)
{
	const TArray<FFluxPrimeTransitionFragment>& Fragments = Wrapper.GetTransitionFragments();
	if (!Fragments.IsValidIndex(FragmentIndex) || !Fragments.IsValidIndex(FragmentIndex + Offset))
	{
		OutError = TEXT("There is no transition to move in that direction.");
		return false;
	}
	if (Fragments[FragmentIndex].TransitionFragment.GetPtr<FFluxPrimeCrowdsAbilityTransition>() ||
		Fragments[FragmentIndex + Offset].TransitionFragment.GetPtr<FFluxPrimeCrowdsAbilityTransition>())
	{
		OutError = TEXT("FFluxPrimeCrowdsAbilityTransition is not registered by Crowds; remove it before reordering.");
		return false;
	}
	return true;
}

void ValidateCrowdsDomain(const FFluxPrimeConfigurationView& View, const EFluxPrimeValidationPass Pass,
	TArray<FFluxPrimeConfigDiagnostic>& OutDiagnostics)
{
	if (Pass != EFluxPrimeValidationPass::Configuration || !View.EntityCatalog)
	{
		return;
	}

	const TArray<FFluxPrimeArchetypeEntityCatalog>& Entries = View.EntityCatalog->ArchetypeEntityCatalog;
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		const UFluxPrimeBaseEntityConfiguration* Identity = Entries[Index].EntityIdentity;
		if (!Identity || Identity->GetDomainName() != FName(TEXT("Crowds")) || !Identity->StateIdentity)
		{
			continue;
		}

		const UFluxPrimeStateConfiguration* StateIdentity = Identity->StateIdentity;
		for (const FFluxPrimeStateDataEditor& StateData : StateIdentity->StateData)
		{
			const FFluxPrimeBaseStateTransition* Transition =
				StateData.Transition.GetPtr<FFluxPrimeBaseStateTransition>();
			if (!Transition)
			{
				continue;
			}

			for (const FFluxPrimeTransitionFragment& Fragment : Transition->GetTransitionFragments())
			{
				if (Fragment.TransitionFragment.GetScriptStruct() == FFluxPrimeCrowdsAbilityTransition::StaticStruct())
				{
					const FString Field = FString::Printf(TEXT("ArchetypeEntityCatalog[%d].StateData.Transition"), Index);
					FluxPrimeCapabilities::AddDiagnostic(OutDiagnostics, EFluxPrimeConfigSeverity::Error,
						TEXT("State.AbilityTransitionUnsupported"), Field,
						FString::Printf(TEXT("Archetype %d state '%s' uses FFluxPrimeCrowdsAbilityTransition, which Crowds does not register."),
							Index, *StateData.IdentityState.ToString()),
						EFluxPrimeConfigRole::Any, StateIdentity,
						TEXT("Remove the ability transition or replace it with a registered transition."));
				}
			}
		}
	}
}

FFluxPrimeDomainDescriptor MakeCrowdsDomainDescriptor()
{
	FFluxPrimeDomainDescriptor Descriptor;
	Descriptor.Domain = FName(TEXT("Crowds"));
	Descriptor.OwnerModule = FName(TEXT("fluxPrimeCrowds"));
	Descriptor.GetDefaultIdentityClass = &GetCrowdsDefaultIdentityClass;
	Descriptor.Validate = &ValidateCrowdsDomain;
	Descriptor.CanMoveTransition = &CanMoveCrowdsTransition;

	Descriptor.Limits.MaxCatalogEntries = 128;
	Descriptor.Limits.MaxPoolCapacity = 32767;
	Descriptor.Limits.MaxGlobalStates = FluxPrimeMaxGlobalStateCount;
	Descriptor.Limits.bHasSizeRange = true;
	Descriptor.Limits.MinSize = 1;
	Descriptor.Limits.MaxSize = 32767;
	Descriptor.Limits.bHasHealthRange = true;
	Descriptor.Limits.MinHealth = 1.0f;
	Descriptor.Limits.MaxHealth = 32767.0f;

	Descriptor.RequiredModules.Add({EFluxPrimeModuleRole::Data, 1, 1, false});
	Descriptor.RequiredModules.Add({EFluxPrimeModuleRole::Systems, 1, 1, false});
	Descriptor.RequiredModules.Add({EFluxPrimeModuleRole::Spawner, 0, 1, true});

	Descriptor.Precedence.Add({EFluxPrimeModuleRole::Data, EFluxPrimeModuleRole::Systems});

	Descriptor.bAcceptsNeutralModule = true;
	Descriptor.bAcceptsNeutralIdentity = false;
	return Descriptor;
}

const FDelegateHandle GCrowdsDomainHandle =
	FFluxPrimeStateMachineRegistry::Get().RegisterDomain(MakeCrowdsDomainDescriptor());
}

FLUXPRIME_REGISTER_STATE_OWNED(fluxPrimeCrowds, Crowds, FFluxPrimeCrowdsWalkState);
FLUXPRIME_REGISTER_STATE_OWNED(fluxPrimeCrowds, Crowds, FFluxPrimeCrowdsIdleState);
FLUXPRIME_REGISTER_STATE_INIT_OWNED(fluxPrimeCrowds, Crowds, FFluxPrimeCrowdsAbilityState, &InitializeAbilityState);
FLUXPRIME_REGISTER_STATE_INIT_OWNED(fluxPrimeCrowds, Crowds, FFluxPrimeCrowdsDeadState, &InitializeDeadState);

FLUXPRIME_REGISTER_TRANSITION_INIT_OWNED(fluxPrimeCrowds, Crowds, FFluxPrimeCrowdsDistanceTransition, &InitializeDistanceTransition);
FLUXPRIME_REGISTER_TRANSITION_INIT_OWNED(fluxPrimeCrowds, Crowds, FFluxPrimeCrowdsDeadTransition, &InitializeDeadTransition);

FLUXPRIME_REGISTER_TRANSITION_WRAPPER_DEFAULT_OWNED(fluxPrimeCrowds, Crowds, FFluxPrimeCrowdsStateTransition, &InitializeCrowdsTransitionWrapper);
