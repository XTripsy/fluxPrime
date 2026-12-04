// Fill out your copyright notice in the Description page of Project Settings.

#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"

#include "Engine/StaticMesh.h"

namespace
{
	const FName MeshSlot(TEXT("Mesh"));
	const FName StateSlot(TEXT("State"));
}

void UFluxPrimeBaseEntityConfiguration::GetConfigurationReferences(TArray<FFluxPrimeConfigReference>& Out) const
{
	FFluxPrimeConfigReference MeshReference;
	MeshReference.Slot = MeshSlot;
	MeshReference.Asset = Mesh.ToSoftObjectPath();
	MeshReference.ExpectedClass = UStaticMesh::StaticClass();
	MeshReference.bRequiredForRegistration = false;
	Out.Add(MoveTemp(MeshReference));

	FFluxPrimeConfigReference StateReference;
	StateReference.Slot = StateSlot;
	StateReference.Asset = StateIdentity ? FSoftObjectPath(StateIdentity.Get()) : FSoftObjectPath();
	StateReference.ExpectedClass = UFluxPrimeStateConfiguration::StaticClass();
	StateReference.bRequiredForRegistration = true;
	Out.Add(MoveTemp(StateReference));
}

bool UFluxPrimeBaseEntityConfiguration::SetConfigurationReference(const FName Slot, UObject* Asset,
	FString& OutError)
{
	if (Slot == MeshSlot)
	{
		if (Asset && !Asset->IsA<UStaticMesh>())
		{
			OutError = TEXT("The Mesh slot expects a UStaticMesh.");
			return false;
		}
		Mesh = TSoftObjectPtr<UStaticMesh>(Cast<UStaticMesh>(Asset));
		return true;
	}

	if (Slot == StateSlot)
	{
		if (Asset && !Asset->IsA<UFluxPrimeStateConfiguration>())
		{
			OutError = TEXT("The State slot expects a UFluxPrimeStateConfiguration.");
			return false;
		}
		StateIdentity = Cast<UFluxPrimeStateConfiguration>(Asset);
		return true;
	}

	OutError = FString::Printf(TEXT("Unsupported configuration reference slot '%s'."), *Slot.ToString());
	return false;
}

void UFluxPrimeBaseEntityConfiguration::GetGlobalTags(FFluxPrimeGlobalTagSnapshot& Out) const
{
	if (!StateIdentity)
	{
		return;
	}

	for (int32 Index = 0; Index < StateIdentity->StateData.Num(); ++Index)
	{
		const FFluxPrimeStateDataEditor& State = StateIdentity->StateData[Index];
		FluxPrimeCapabilities::AddStateTag(Out, State.IdentityState,
			FString::Printf(TEXT("StateData[%d].IdentityState"), Index));
	}
}

void UFluxPrimeBaseEntityConfiguration::ValidateConfiguration(const FFluxPrimeConfigurationView& View,
	const EFluxPrimeValidationPass Pass, TArray<FFluxPrimeConfigDiagnostic>& Out) const
{
	// Shared field validation is added when the editor validation service moves
	// behind this contract; the default intentionally reports nothing.
}

void UFluxPrimeBaseEntityConfiguration::GetConfigurationFacts(FFluxPrimeEntityFacts& Out) const
{
}
