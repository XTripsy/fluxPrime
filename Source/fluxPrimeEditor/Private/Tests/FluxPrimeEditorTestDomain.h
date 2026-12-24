// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Core/FluxPrimeBaseDataModule.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseState.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseTransition.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "FluxPrimeEditorTestDomain.generated.h"

/** Disposable domain identity for editor automation tests (no Crowds dependency). */
UCLASS()
class UFluxPrimeEditorTestIdentity : public UFluxPrimeBaseEntityConfiguration
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere)
	TSoftObjectPtr<UFluxPrimeAnimationData> AnimationData;

	virtual FName GetDomainName() const override { return FName(TEXT("EditorTest")); }

	virtual void GetConfigurationReferences(TArray<FFluxPrimeConfigReference>& Out) const override
	{
		Super::GetConfigurationReferences(Out);
		FFluxPrimeConfigReference Ref;
		Ref.Slot = FName(TEXT("Animation"));
		Ref.Asset = AnimationData.ToSoftObjectPath();
		Ref.ExpectedClass = UFluxPrimeAnimationData::StaticClass();
		Ref.bRequiredForRegistration = true;
		Out.Add(MoveTemp(Ref));
	}

	virtual bool SetConfigurationReference(const FName Slot, UObject* Asset, FString& OutError) override
	{
		if (Slot == FName(TEXT("Animation")))
		{
			if (Asset && !Asset->IsA<UFluxPrimeAnimationData>())
			{
				OutError = TEXT("The Animation slot expects a UFluxPrimeAnimationData asset.");
				return false;
			}
			AnimationData = TSoftObjectPtr<UFluxPrimeAnimationData>(Cast<UFluxPrimeAnimationData>(Asset));
			return true;
		}
		return Super::SetConfigurationReference(Slot, Asset, OutError);
	}
};

USTRUCT()
struct FFluxPrimeEditorTestDataModule : public FFluxPrimeBaseDataModule
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere)
	FFluxPrimeDataConfig TestDataConfig;

	virtual FName GetDomainName() const override { return FName(TEXT("EditorTest")); }
};

USTRUCT()
struct FFluxPrimeEditorTestSystemsModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()

private:
	UPROPERTY(EditAnywhere)
	TObjectPtr<UFluxPrimeSystemsConfiguration> SystemsConfiguration;

public:
	virtual FName GetDomainName() const override { return FName(TEXT("EditorTest")); }
	virtual EFluxPrimeModuleRole GetModuleRole() const override { return EFluxPrimeModuleRole::Systems; }
	virtual const UFluxPrimeSystemsConfiguration* GetSystemsConfiguration() const override { return SystemsConfiguration; }
};

USTRUCT()
struct FFluxPrimeEditorTestSpawnerModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()

public:
	virtual FName GetDomainName() const override { return FName(TEXT("EditorTest")); }
	virtual EFluxPrimeModuleRole GetModuleRole() const override { return EFluxPrimeModuleRole::Spawner; }
};

USTRUCT()
struct FFluxPrimeEditorTestStateA : public FFluxPrimeBaseState
{
	GENERATED_BODY()
};

USTRUCT()
struct FFluxPrimeEditorTestStateB : public FFluxPrimeBaseState
{
	GENERATED_BODY()
};

USTRUCT()
struct FFluxPrimeEditorTestTransitionA : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Tag Config")
	FFluxPrimeDataConfig TestTransitionDataConfig;

	UPROPERTY(EditAnywhere, Category = "Transition")
	float TestThreshold = 100.0f;
};

USTRUCT()
struct FFluxPrimeEditorTestTransitionB : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()
};

/** Intentionally unregistered transition used to test domain CanMoveTransition rejection. */
USTRUCT()
struct FFluxPrimeEditorTestBlockedTransition : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()
};

USTRUCT()
struct FFluxPrimeEditorTestTransitionWrapper : public FFluxPrimeBaseStateTransition
{
	GENERATED_BODY()
};
