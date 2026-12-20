// Fill out your copyright notice in the Description page of Project Settings.


#include "Generics/Data/FluxPrimeAnimationIdentity.h"

#if WITH_EDITOR
void UFluxPrimeAnimationData::SyncDataAnimationsFromClips(TArray<int32>* OutOutOfRangeEntries)
{
	if (OutOutOfRangeEntries)
	{
		OutOutOfRangeEntries->Reset();
	}

	for (int32 Index = 0; Index < DataAnimations.Num(); ++Index)
	{
		FFluxPrimeAnimationDefinition& Entry = DataAnimations[Index];
		const int32 AnimIndex = Entry.AnimationIndex;

		if (!Animations.IsValidIndex(AnimIndex))
		{
			Entry.AnimationStartFrame = 0;
			Entry.AnimationEndFrame = 0;
			if (OutOutOfRangeEntries)
			{
				OutOutOfRangeEntries->Add(Index);
			}
			continue;
		}

		Entry.AnimationStartFrame = Animations[AnimIndex].StartFrame;
		Entry.AnimationEndFrame = Animations[AnimIndex].EndFrame;
	}
}

void UFluxPrimeAnimationData::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName MemberPropertyName = (PropertyChangedEvent.MemberProperty != nullptr) ? PropertyChangedEvent.MemberProperty->GetFName() : NAME_None;

	if (MemberPropertyName == GET_MEMBER_NAME_CHECKED(UFluxPrimeAnimationData, DataAnimations) ||
		MemberPropertyName == GET_MEMBER_NAME_CHECKED(UFluxPrimeAnimationData, Animations))
	{
		SyncDataAnimationsFromClips();
	}
}
#endif
