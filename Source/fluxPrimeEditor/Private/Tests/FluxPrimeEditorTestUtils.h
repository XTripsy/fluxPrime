// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "StructUtils/InstancedStruct.h"
#include "Tests/FluxPrimeEditorTestDomain.h"
#include "UObject/Field.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace FluxPrimeEditorTest
{
	inline const FName EditorTestDomainName(TEXT("EditorTest"));
	inline const FName EditorTestOwnerModule(TEXT("FluxPrimeEditorTest"));

	/** Registers the disposable EditorTest domain for the lifetime of the scope. */
	struct FScopedEditorTestDomain
	{
		FScopedEditorTestDomain()
		{
			if (RefCount()++ == 0)
			{
				Register();
			}
		}

		~FScopedEditorTestDomain()
		{
			if (--RefCount() == 0)
			{
				FFluxPrimeStateMachineRegistry::Get().UnregisterOwner(EditorTestOwnerModule);
			}
		}

	private:
		static int32& RefCount()
		{
			static int32 Count = 0;
			return Count;
		}

		static UClass* GetDefaultIdentityClass()
		{
			return UFluxPrimeEditorTestIdentity::StaticClass();
		}

		static bool CanMoveTestTransition(const FFluxPrimeBaseStateTransition& Wrapper,
			const int32 FragmentIndex, const int32 Offset, FString& OutError)
		{
			const TArray<FFluxPrimeTransitionFragment>& Fragments = Wrapper.GetTransitionFragments();
			if (!Fragments.IsValidIndex(FragmentIndex) || !Fragments.IsValidIndex(FragmentIndex + Offset))
			{
				OutError = TEXT("There is no transition to move in that direction.");
				return false;
			}
			if (Fragments[FragmentIndex].TransitionFragment.GetPtr<FFluxPrimeEditorTestBlockedTransition>() ||
				Fragments[FragmentIndex + Offset].TransitionFragment.GetPtr<FFluxPrimeEditorTestBlockedTransition>())
			{
				OutError = TEXT("FFluxPrimeEditorTestBlockedTransition is not registered; remove it before reordering.");
				return false;
			}
			return true;
		}

		static void Register()
		{
			FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();

			FFluxPrimeDomainDescriptor Descriptor;
			Descriptor.Domain = EditorTestDomainName;
			Descriptor.OwnerModule = EditorTestOwnerModule;
			Descriptor.GetDefaultIdentityClass = &GetDefaultIdentityClass;
			Descriptor.CanMoveTransition = &CanMoveTestTransition;
			Descriptor.Limits.MaxCatalogEntries = 128;
			Descriptor.Limits.MaxPoolCapacity = 32767;
			Descriptor.Limits.MaxGlobalStates = FluxPrimeMaxGlobalStateCount;
			Descriptor.RequiredModules.Add({EFluxPrimeModuleRole::Data, 1, 1, false});
			Descriptor.RequiredModules.Add({EFluxPrimeModuleRole::Systems, 1, 1, false});
			Descriptor.RequiredModules.Add({EFluxPrimeModuleRole::Spawner, 0, 1, true});
			Descriptor.Precedence.Add({EFluxPrimeModuleRole::Data, EFluxPrimeModuleRole::Systems});
			Descriptor.bAcceptsNeutralModule = true;
			Descriptor.bAcceptsNeutralIdentity = false;
			Registry.RegisterDomain(MoveTemp(Descriptor));

			FFluxPrimeRegisteredStateType StateA;
			StateA.OwnerModule = EditorTestOwnerModule;
			StateA.DomainName = EditorTestDomainName;
			StateA.GetStruct = &FFluxPrimeEditorTestStateA::StaticStruct;
			Registry.RegisterState(StateA);

			FFluxPrimeRegisteredStateType StateB;
			StateB.OwnerModule = EditorTestOwnerModule;
			StateB.DomainName = EditorTestDomainName;
			StateB.GetStruct = &FFluxPrimeEditorTestStateB::StaticStruct;
			Registry.RegisterState(StateB);

			FFluxPrimeRegisteredTransitionType TransA;
			TransA.OwnerModule = EditorTestOwnerModule;
			TransA.DomainName = EditorTestDomainName;
			TransA.GetStruct = &FFluxPrimeEditorTestTransitionA::StaticStruct;
			Registry.RegisterTransition(TransA);

			FFluxPrimeRegisteredTransitionType TransB;
			TransB.OwnerModule = EditorTestOwnerModule;
			TransB.DomainName = EditorTestDomainName;
			TransB.GetStruct = &FFluxPrimeEditorTestTransitionB::StaticStruct;
			Registry.RegisterTransition(TransB);

			FFluxPrimeRegisteredTransitionWrapperType Wrapper;
			Wrapper.OwnerModule = EditorTestOwnerModule;
			Wrapper.DomainName = EditorTestDomainName;
			Wrapper.GetStruct = &FFluxPrimeEditorTestTransitionWrapper::StaticStruct;
			Wrapper.bDefaultWrapper = true;
			Registry.RegisterTransitionWrapper(Wrapper);
		}
	};

	/** Fixture package that stays transient so package-dirty assertions are meaningful. */
	struct FFluxPrimeEditorFixture
	{
		FScopedEditorTestDomain DomainScope;
		UPackage* Package = nullptr;
		UFluxPrimeModuleConfiguration* Manager = nullptr;
		UFluxPrimeDataStoreConfiguration* DataStore = nullptr;
		UFluxPrimeSystemsConfiguration* Systems = nullptr;

		FFluxPrimeEditorFixture()
		{
			Package = NewObject<UPackage>(nullptr,
				MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("FluxPrimeEditorFixture")), RF_Transient);
			Package->SetFlags(RF_Transient);

			Manager = NewObject<UFluxPrimeModuleConfiguration>(Package);
			DataStore = NewObject<UFluxPrimeDataStoreConfiguration>(Package);
			Systems = NewObject<UFluxPrimeSystemsConfiguration>(Package);
		}
	};

	/** Sets a private UObject property on an instanced struct without changing the runtime API. */
	inline void SetObjectProperty(FInstancedStruct& Fragment, const FName PropertyName, UObject* Value)
	{
		UScriptStruct* Struct = const_cast<UScriptStruct*>(Fragment.GetScriptStruct());
		check(Struct);
		FObjectPropertyBase* Property = FindFProperty<FObjectPropertyBase>(Struct, PropertyName);
		checkf(Property, TEXT("No object property '%s' on %s"), *PropertyName.ToString(), *Struct->GetName());
		Property->SetObjectPropertyValue_InContainer(Fragment.GetMutableMemory(), Value);
	}

	inline FInstancedStruct MakeDataModule(UFluxPrimeDataStoreConfiguration* DataStore)
	{
		FInstancedStruct Fragment = FInstancedStruct::Make<FFluxPrimeEditorTestDataModule>();
		if (DataStore)
		{
			// Private serialized property; tests set it by reflection instead of widening the runtime API.
			SetObjectProperty(Fragment, TEXT("DataStoreIdentity"), DataStore);
		}
		return Fragment;
	}

	inline FInstancedStruct MakeSystemsModule(UFluxPrimeSystemsConfiguration* Systems)
	{
		FInstancedStruct Fragment = FInstancedStruct::Make<FFluxPrimeEditorTestSystemsModule>();
		if (Systems)
		{
			SetObjectProperty(Fragment, TEXT("SystemsConfiguration"), Systems);
		}
		return Fragment;
	}

	inline FInstancedStruct MakeSpawnerModule()
	{
		return FInstancedStruct::Make<FFluxPrimeEditorTestSpawnerModule>();
	}

	/** Data, systems, spawner in the order the runtime requires. */
	inline void ConfigureValidManager(FFluxPrimeEditorFixture& Fixture)
	{
		Fixture.Manager->ModuleFragments.Add(MakeDataModule(Fixture.DataStore));
		Fixture.Manager->ModuleFragments.Add(MakeSystemsModule(Fixture.Systems));
		Fixture.Manager->ModuleFragments.Add(MakeSpawnerModule());
	}
}

#endif
