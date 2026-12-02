// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Domains/Crowds/Modules/FluxPrimeCrowdsDataModule.h"
#include "Domains/Crowds/Modules/FluxPrimeCrowdsSpawnerModule.h"
#include "Domains/Crowds/Modules/FluxPrimeCrowdsSystemsModule.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Field.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace FluxPrimeEditorTest
{
	/** Fixture package that stays transient so package-dirty assertions are meaningful. */
	struct FFluxPrimeEditorFixture
	{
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
		FInstancedStruct Fragment = FInstancedStruct::Make<FFluxPrimeCrowdsDataModule>();
		if (DataStore)
		{
			// Private serialized property; tests set it by reflection instead of widening the runtime API.
			SetObjectProperty(Fragment, TEXT("DataStoreIdentity"), DataStore);
		}
		return Fragment;
	}

	inline FInstancedStruct MakeSystemsModule(UFluxPrimeSystemsConfiguration* Systems)
	{
		FInstancedStruct Fragment = FInstancedStruct::Make<FFluxPrimeCrowdsSystemsModule>();
		if (Systems)
		{
			SetObjectProperty(Fragment, TEXT("SystemsConfiguration"), Systems);
		}
		return Fragment;
	}

	inline FInstancedStruct MakeSpawnerModule()
	{
		return FInstancedStruct::Make<FFluxPrimeCrowdsSpawnerModule>();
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
