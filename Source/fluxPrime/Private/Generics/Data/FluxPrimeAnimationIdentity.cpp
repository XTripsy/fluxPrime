// Fill out your copyright notice in the Description page of Project Settings.

#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Serialization/CustomVersion.h"
#include "fluxPrime.h"

namespace FluxPrimeAnimationVersion
{
	const FGuid Key(0xA87F7F13, 0x4B024D98, 0x9CA8DBFA, 0x4CE86DC1);
	constexpr int32 StateVariants = 1;
	const FCustomVersionRegistration Registration(Key, StateVariants, TEXT("FluxPrimeAnimation"));
}

void UFluxPrimeAnimationData::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FluxPrimeAnimationVersion::Key);
	if (Ar.IsLoading() && Ar.IsPersistent() && HasAnyFlags(RF_WasLoaded))
	{
		// Capture the package version while the loading archive is available.
		bNeedsVariantMigration = Ar.CustomVer(FluxPrimeAnimationVersion::Key) < FluxPrimeAnimationVersion::StateVariants;
	}
	Super::Serialize(Ar);
}

void UFluxPrimeAnimationData::PostLoad()
{
	Super::PostLoad();

	if (!bNeedsVariantMigration)
	{
		return;
	}
	bNeedsVariantMigration = false;

	for (FFluxPrimeAnimationDefinition& Definition : DataAnimations)
	{
		if (GetEffectiveVariants(Definition).IsEmpty())
		{
			FFluxPrimeAnimationVariant& Clip = Definition.Variants.AddDefaulted_GetRef();
			Clip.AnimationIndex = Definition.AnimationIndex;
			Clip.AnimationStartFrame = Definition.AnimationStartFrame;
			Clip.AnimationEndFrame = Definition.AnimationEndFrame;
			Clip.Notifies = Definition.Notifies;
			Definition.bRerollOnLoop = false;
		}
	}
}

#if WITH_EDITOR
void UFluxPrimeAnimationData::RefreshAnimationBounds()
{
	bool bModified = false;
	auto Refresh = [this, &bModified](auto& Clip, int32 StateIndex, int32 VariantIndex)
	{
		const int32 Index = Clip.AnimationIndex;
		if (!Animations.IsValidIndex(Index) || NumFrames < 1 || NumFrames > MAX_uint16 ||
			Animations[Index].StartFrame < 0 || Animations[Index].EndFrame < Animations[Index].StartFrame ||
			Animations[Index].EndFrame >= NumFrames)
		{
			UE_LOG(LogFluxPrime, Warning, TEXT("%s DataAnimations[%d] variant %d has invalid bake or index %d. Cached bounds retained."),
				*GetPathName(), StateIndex, VariantIndex, Index);
			return;
		}

		const auto& Baked = Animations[Index];
		if (Clip.AnimationStartFrame == Baked.StartFrame && Clip.AnimationEndFrame == Baked.EndFrame)
		{
			return;
		}
		if (!Clip.Notifies.IsEmpty())
		{
			UE_LOG(LogFluxPrime, Warning, TEXT("%s DataAnimations[%d] variant %d changed bounds [%d,%d] to [%d,%d]. Review absolute notify frames."),
				*GetPathName(), StateIndex, VariantIndex, Clip.AnimationStartFrame, Clip.AnimationEndFrame,
				Baked.StartFrame, Baked.EndFrame);
		}
		if (!bModified)
		{
			Modify();
			bModified = true;
		}
		Clip.AnimationStartFrame = Baked.StartFrame;
		Clip.AnimationEndFrame = Baked.EndFrame;
	};

	for (int32 StateIndex = 0; StateIndex < DataAnimations.Num(); ++StateIndex)
	{
		FFluxPrimeAnimationDefinition& Definition = DataAnimations[StateIndex];
		// Keep the single-clip playback cache valid during rollout.
		Refresh(Definition, StateIndex, INDEX_NONE);
		for (int32 VariantIndex = 0; VariantIndex < Definition.Variants.Num(); ++VariantIndex)
		{
			Refresh(Definition.Variants[VariantIndex], StateIndex, VariantIndex);
		}
	}
}

void UFluxPrimeAnimationData::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	// UObject forwards nested chain edits with the owning array as the member.
	const FName Member = PropertyChangedEvent.GetMemberPropertyName();
	if (Member == GET_MEMBER_NAME_CHECKED(UFluxPrimeAnimationData, DataAnimations) ||
		Member == GET_MEMBER_NAME_CHECKED(UFluxPrimeAnimationData, Animations) ||
		Member == GET_MEMBER_NAME_CHECKED(UFluxPrimeAnimationData, NumFrames))
	{
		RefreshAnimationBounds();
	}
	Super::PostEditChangeProperty(PropertyChangedEvent);
}
#endif
