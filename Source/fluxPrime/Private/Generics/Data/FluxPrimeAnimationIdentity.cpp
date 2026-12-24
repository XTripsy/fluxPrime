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
			Clip.Weight = 1.0f;
			Clip.Notifies = Definition.Notifies;
			Definition.bRerollOnLoop = false;
		}
	}
}

#if WITH_EDITOR
void UFluxPrimeAnimationData::RefreshAnimationBounds()
{
	SyncDataAnimationsFromClips(nullptr);
}

void UFluxPrimeAnimationData::SyncDataAnimationsFromClips(TArray<int32>* OutOutOfRangeEntries)
{
	if (OutOutOfRangeEntries)
	{
		OutOutOfRangeEntries->Reset();
	}

	bool bModified = false;
	auto Refresh = [this, &bModified, OutOutOfRangeEntries](auto& Clip, int32 StateIndex, int32 VariantIndex, bool bReportInvalid)
	{
		const int32 Index = Clip.AnimationIndex;
		if (!Animations.IsValidIndex(Index) || NumFrames < 1 || NumFrames > MAX_uint16 ||
			Animations[Index].StartFrame < 0 || Animations[Index].EndFrame < Animations[Index].StartFrame ||
			Animations[Index].EndFrame >= NumFrames)
		{
			if (bReportInvalid)
			{
				if (VariantIndex == INDEX_NONE)
				{
					UE_LOG(LogFluxPrime, Warning,
						TEXT("%s DataAnimations[%d] has invalid bake or index %d. Cached bounds retained."),
						*GetPathName(), StateIndex, Index);
				}
				else
				{
					UE_LOG(LogFluxPrime, Warning,
						TEXT("%s DataAnimations[%d].Variants[%d] has invalid bake or index %d. Cached bounds retained."),
						*GetPathName(), StateIndex, VariantIndex, Index);
				}

				if (OutOutOfRangeEntries)
				{
					OutOutOfRangeEntries->AddUnique(StateIndex);
				}
			}
			return;
		}

		const FAnimToTextureAnimInfo& Baked = Animations[Index];
		if (Clip.AnimationStartFrame == Baked.StartFrame && Clip.AnimationEndFrame == Baked.EndFrame)
		{
			return;
		}

		if (bReportInvalid && !Clip.Notifies.IsEmpty())
		{
			if (VariantIndex == INDEX_NONE)
			{
				UE_LOG(LogFluxPrime, Warning,
					TEXT("%s DataAnimations[%d] changed bounds [%d,%d] to [%d,%d]. Review absolute notify frames."),
					*GetPathName(), StateIndex, Clip.AnimationStartFrame, Clip.AnimationEndFrame,
					Baked.StartFrame, Baked.EndFrame);
			}
			else
			{
				UE_LOG(LogFluxPrime, Warning,
					TEXT("%s DataAnimations[%d].Variants[%d] changed bounds [%d,%d] to [%d,%d]. Review absolute notify frames."),
					*GetPathName(), StateIndex, VariantIndex, Clip.AnimationStartFrame, Clip.AnimationEndFrame,
					Baked.StartFrame, Baked.EndFrame);
			}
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
		const bool bHasVariants = !Definition.Variants.IsEmpty();

		// Keep legacy scalar cache synced during rollout; report legacy errors only when Variants is empty.
		Refresh(Definition, StateIndex, INDEX_NONE, !bHasVariants);

		for (int32 VariantIndex = 0; VariantIndex < Definition.Variants.Num(); ++VariantIndex)
		{
			Refresh(Definition.Variants[VariantIndex], StateIndex, VariantIndex, true);
		}
	}
}

void UFluxPrimeAnimationData::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	// UObject forwards nested chain edits with the owning array as the member.
	const FName MemberPropertyName = PropertyChangedEvent.GetMemberPropertyName();

	if (MemberPropertyName == GET_MEMBER_NAME_CHECKED(UFluxPrimeAnimationData, DataAnimations) ||
		MemberPropertyName == GET_MEMBER_NAME_CHECKED(UFluxPrimeAnimationData, Animations) ||
		MemberPropertyName == GET_MEMBER_NAME_CHECKED(UFluxPrimeAnimationData, NumFrames))
	{
		RefreshAnimationBounds();
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);
}
#endif
