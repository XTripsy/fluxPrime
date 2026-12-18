// Fill out your copyright notice in the Description page of Project Settings.

#include "Data/FluxPrimeCrowdsIdentity.h"

#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"

namespace
{
	const FName AnimationSlot(TEXT("Animation"));
}

void UFluxPrimeCrowdsIdentity::GetConfigurationReferences(TArray<FFluxPrimeConfigReference>& Out) const
{
	Super::GetConfigurationReferences(Out);

	FFluxPrimeConfigReference Reference;
	Reference.Slot = AnimationSlot;
	Reference.Asset = AnimationData.ToSoftObjectPath();
	Reference.ExpectedClass = UFluxPrimeAnimationData::StaticClass();
	Reference.bRequiredForRegistration = true;
	Out.Add(MoveTemp(Reference));
}

bool UFluxPrimeCrowdsIdentity::SetConfigurationReference(const FName Slot, UObject* Asset, FString& OutError)
{
	if (Slot == AnimationSlot)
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

void UFluxPrimeCrowdsIdentity::GetGlobalTags(FFluxPrimeGlobalTagSnapshot& Out) const
{
	Super::GetGlobalTags(Out);

	const UFluxPrimeAnimationData* Animation = AnimationData.LoadSynchronous();
	if (!Animation)
	{
		return;
	}

	for (int32 DefinitionIndex = 0; DefinitionIndex < Animation->DataAnimations.Num(); ++DefinitionIndex)
	{
		const auto Variants = UFluxPrimeAnimationData::GetEffectiveVariants(Animation->DataAnimations[DefinitionIndex]);
		for (int32 VariantIndex = 0; VariantIndex < Variants.Num(); ++VariantIndex)
		{
			const auto& Notifies = Variants[VariantIndex].Notifies;
			for (int32 NotifyIndex = 0; NotifyIndex < Notifies.Num(); ++NotifyIndex)
			{
				const FGameplayTag Tag = Notifies[NotifyIndex].AnimationNotifyTag;
				FluxPrimeCapabilities::AddNotifyTag(Out, Tag, Tag.IsValid() ? FString() :
					FString::Printf(TEXT("Animation.DataAnimations[%d].Variants[%d].Notifies[%d].AnimationNotifyTag"),
						DefinitionIndex, VariantIndex, NotifyIndex));
			}
		}
	}
}

void UFluxPrimeCrowdsIdentity::GetConfigurationFacts(FFluxPrimeEntityFacts& Out) const
{
	Super::GetConfigurationFacts(Out);

	if (AbilityIdentity.IsValid())
	{
		FFluxPrimeTagFact Fact;
		Fact.Tag = AbilityIdentity;
		Fact.Owner = GetPathName();
		Fact.Field = TEXT("AbilityIdentity");
		Fact.Role = EFluxPrimeConfigRole::Any;
		Out.RequestedAbilityTags.Add(MoveTemp(Fact));
	}
}

void UFluxPrimeCrowdsIdentity::ValidateConfiguration(const FFluxPrimeConfigurationView& View,
	const EFluxPrimeValidationPass Pass, TArray<FFluxPrimeConfigDiagnostic>& Out) const
{
	Super::ValidateConfiguration(View, Pass, Out);

	// Health is domain data, so its numeric bound is the domain's, not a framework constant.
	if (Pass != EFluxPrimeValidationPass::Draft && Pass != EFluxPrimeValidationPass::CatalogEntry)
	{
		return;
	}

	const FFluxPrimeDomainDescriptor* Descriptor =
		FFluxPrimeStateMachineRegistry::Get().FindDomain(GetDomainName());
	if (!Descriptor)
	{
		return;
	}

	const int32 MaxHealth = Descriptor->Limits.bHasHealthRange
		? FMath::FloorToInt(Descriptor->Limits.MaxHealth)
		: 32767;
	const int32 MinHealth = Pass == EFluxPrimeValidationPass::Draft ? 0
		: (Descriptor->Limits.bHasHealthRange
			? FMath::CeilToInt(Descriptor->Limits.MinHealth)
			: 1);

	if (Health >= MinHealth && Health <= MaxHealth)
	{
		return;
	}

	const FName Code = Pass == EFluxPrimeValidationPass::Draft
		? FName(TEXT("Draft.HealthRange"))
		: FName(TEXT("Catalog.HealthRange"));
	// Health belongs to the identity asset, not the catalog entry that references it.
	const FString Field(TEXT("Health"));

	FluxPrimeCapabilities::AddDiagnostic(Out, EFluxPrimeConfigSeverity::Error, Code, Field,
		FString::Printf(TEXT("Identity '%s' has health %d; the domain requires %d..%d."),
			*Identity.ToString(), Health, MinHealth, MaxHealth),
		EFluxPrimeConfigRole::Any, this,
		FString::Printf(TEXT("Set Health between %d and %d."), MinHealth, MaxHealth));
}
