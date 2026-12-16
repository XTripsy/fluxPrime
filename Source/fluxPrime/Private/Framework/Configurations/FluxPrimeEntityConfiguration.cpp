// Copyright Epic Games, Inc. All Rights Reserved.

#include "Framework/Configurations/FluxPrimeEntityConfiguration.h"

#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"

namespace FluxPrimeEntityConfigurationPrivate
{
	const FName AnimationSlot(TEXT("Animation"));
}

void UFluxPrimeEntityConfiguration::GetConfigurationReferences(TArray<FFluxPrimeConfigReference>& Out) const
{
	Super::GetConfigurationReferences(Out);

	FFluxPrimeConfigReference Reference;
	Reference.Slot = FluxPrimeEntityConfigurationPrivate::AnimationSlot;
	Reference.Asset = AnimationData.ToSoftObjectPath();
	Reference.ExpectedClass = UFluxPrimeAnimationData::StaticClass();
	Reference.bRequiredForRegistration = false;
	Out.Add(MoveTemp(Reference));
}

bool UFluxPrimeEntityConfiguration::SetConfigurationReference(const FName Slot, UObject* Asset, FString& OutError)
{
	if (Slot == FluxPrimeEntityConfigurationPrivate::AnimationSlot)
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

void UFluxPrimeEntityConfiguration::GetGlobalTags(FFluxPrimeGlobalTagSnapshot& Out) const
{
	Super::GetGlobalTags(Out);

	const UFluxPrimeAnimationData* Animation = AnimationData.LoadSynchronous();
	if (!Animation)
	{
		return;
	}

	for (int32 DefinitionIndex = 0; DefinitionIndex < Animation->DataAnimations.Num(); ++DefinitionIndex)
	{
		const FFluxPrimeAnimationDefinition& Definition = Animation->DataAnimations[DefinitionIndex];
		for (int32 NotifyIndex = 0; NotifyIndex < Definition.Notifies.Num(); ++NotifyIndex)
		{
			FluxPrimeCapabilities::AddNotifyTag(Out, Definition.Notifies[NotifyIndex].AnimationNotifyTag,
				FString::Printf(TEXT("Animation.DataAnimations[%d].Notifies[%d]"),
					DefinitionIndex, NotifyIndex));
		}
	}
}
