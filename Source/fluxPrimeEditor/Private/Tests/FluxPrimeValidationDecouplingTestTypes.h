// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Core/FluxPrimeBaseDataModule.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseState.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseTransition.h"
#include "FluxPrimeValidationDecouplingTestTypes.generated.h"

/** Configurable-domain module for testing dynamic catalog limits without domain dependencies. */
USTRUCT()
struct FFluxPrimeDecouplingDomainModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()

public:
	virtual FName GetDomainName() const override { return DomainName; }
	virtual EFluxPrimeModuleRole GetModuleRole() const override { return EFluxPrimeModuleRole::Other; }

	FName DomainName = NAME_None;
};

/** Neutral systems module wrapper for decoupling validation tests. */
USTRUCT()
struct FFluxPrimeDecouplingSystemsModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()

public:
	virtual FName GetDomainName() const override { return DomainName; }
	virtual EFluxPrimeModuleRole GetModuleRole() const override { return EFluxPrimeModuleRole::Systems; }
	virtual const UFluxPrimeSystemsConfiguration* GetSystemsConfiguration() const override { return SystemsConfiguration; }

	void SetSystemsConfiguration(UFluxPrimeSystemsConfiguration* InConfig) { SystemsConfiguration = InConfig; }

	FName DomainName = NAME_None;

private:
	UPROPERTY(EditAnywhere)
	TObjectPtr<UFluxPrimeSystemsConfiguration> SystemsConfiguration;
};

/** Data module subclass emitting an optional programmatic consumer alongside base schema entries. */
USTRUCT()
struct FFluxPrimeDecouplingProgrammaticDataModule : public FFluxPrimeBaseDataModule
{
	GENERATED_BODY()

public:
	virtual FName GetDomainName() const override { return DomainName; }

	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const override
	{
		FFluxPrimeBaseDataModule::GetDataConsumers(Out);

		if (bEmitExtraConsumer)
		{
			FFluxPrimeDataConsumer Extra;
			Extra.Config = ExtraProgrammaticConfig;
			Extra.Field = ExtraField;
			Extra.bServer = true;
			Extra.bClient = bExtraClient;
			Out.Add(MoveTemp(Extra));
		}
	}

	FName DomainName = NAME_None;
	FFluxPrimeDataConfig ExtraProgrammaticConfig;
	FString ExtraField = TEXT("ExtraProgrammaticBuffer");
	bool bEmitExtraConsumer = false;
	bool bExtraClient = false;
};

/** System fragment declaring both a reflected UPROPERTY config and programmatic GetDataConsumers() entries. */
USTRUCT()
struct FFluxPrimeDecouplingProgrammaticSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const override
	{
		if (bEmitProgrammaticConsumer)
		{
			FFluxPrimeDataConsumer Consumer;
			Consumer.Config = ProgrammaticConfig;
			Consumer.Field = ProgrammaticField;
			Consumer.bServer = AvailableOnLocalServer;
			Consumer.bClient = AvailableOnLocalClient;
			Out.Add(MoveTemp(Consumer));
		}

		if (bEmitDuplicateReflected)
		{
			FFluxPrimeDataConsumer Duplicate;
			Duplicate.Config = ReflectedConfig;
			Duplicate.Field = TEXT("ReflectedConfig");
			Duplicate.bServer = AvailableOnLocalServer;
			Duplicate.bClient = AvailableOnLocalClient;
			Out.Add(MoveTemp(Duplicate));
		}
	}

	virtual void GetConfigurationFacts(FFluxPrimeSystemFacts& Out) const override
	{
		Out.bServer = AvailableOnLocalServer;
		Out.bClient = AvailableOnLocalClient;
		for (const FGameplayTag& Tag : GameplayNotifyTags)
		{
			if (!Tag.IsValid()) continue;
			Out.GameplayNotifyTags.Add({ Tag, TEXT("FFluxPrimeDecouplingProgrammaticSystem"), TEXT("GameplayNotifyTags"), EFluxPrimeConfigRole::Server });
		}
		for (const FGameplayTag& Tag : CosmeticNotifyTags)
		{
			if (!Tag.IsValid()) continue;
			Out.CosmeticNotifyTags.Add({ Tag, TEXT("FFluxPrimeDecouplingProgrammaticSystem"), TEXT("CosmeticNotifyTags"), EFluxPrimeConfigRole::Any });
		}
	}

	UPROPERTY(EditAnywhere)
	FFluxPrimeDataConfig ReflectedConfig;

	FFluxPrimeDataConfig ProgrammaticConfig;
	FString ProgrammaticField = TEXT("ProgrammaticBuffer");
	bool bEmitProgrammaticConsumer = true;
	bool bEmitDuplicateReflected = false;
	TArray<FGameplayTag> GameplayNotifyTags;
	TArray<FGameplayTag> CosmeticNotifyTags;
};

/** Configurable-domain entity identity for testing neutral vs strict state machine validation. */
UCLASS()
class UFluxPrimeDecouplingDomainIdentity : public UFluxPrimeBaseEntityConfiguration
{
	GENERATED_BODY()

public:
	virtual FName GetDomainName() const override { return DomainName; }

	FName DomainName = NAME_None;
};

USTRUCT()
struct FFluxPrimeDecouplingNeutralState : public FFluxPrimeBaseState
{
	GENERATED_BODY()
};

USTRUCT()
struct FFluxPrimeDecouplingNeutralTransition : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()
};

USTRUCT()
struct FFluxPrimeDecouplingNeutralWrapper : public FFluxPrimeBaseStateTransition
{
	GENERATED_BODY()
};

USTRUCT()
struct FFluxPrimeDecouplingDomainState : public FFluxPrimeBaseState
{
	GENERATED_BODY()
};

USTRUCT()
struct FFluxPrimeDecouplingDomainTransition : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()
};

USTRUCT()
struct FFluxPrimeDecouplingDomainWrapper : public FFluxPrimeBaseStateTransition
{
	GENERATED_BODY()
};
