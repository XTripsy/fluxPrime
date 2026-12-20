// Copyright Epic Games, Inc. All Rights Reserved.

#include "Settings/FluxPrimeEditorSettings.h"

UFluxPrimeEditorSettings::UFluxPrimeEditorSettings()
	: DefaultVATBaseMaterial(FSoftObjectPath(TEXT("/fluxPrime/VAT-BaseMaterial/M_BaseBone.M_BaseBone")))
{
}

const FFluxPrimeAuthoringProfile* UFluxPrimeEditorSettings::FindProfile(const FName ProfileName) const
{
	if (ProfileName.IsNone()) return nullptr;

	return Profiles.FindByPredicate([ProfileName](const FFluxPrimeAuthoringProfile& Profile)
	{
		return Profile.ProfileName == ProfileName;
	});
}

FName UFluxPrimeEditorSettings::GetEffectiveDefaultProfileName() const
{
	if (!DefaultProfile.IsNone() && FindProfile(DefaultProfile))
	{
		return DefaultProfile;
	}

	for (const FFluxPrimeAuthoringProfile& Profile : Profiles)
	{
		if (!Profile.ProfileName.IsNone()) return Profile.ProfileName;
	}

	return NAME_None;
}
