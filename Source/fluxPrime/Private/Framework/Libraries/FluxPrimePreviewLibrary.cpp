// Copyright Epic Games, Inc. All Rights Reserved.

#include "Framework/Libraries/FluxPrimePreviewLibrary.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"

namespace FluxPrimePreviewLibraryPrivate
{
	const FName MeshSlot(TEXT("Mesh"));
	const FName AnimationSlot(TEXT("Animation"));

	template<typename TAsset>
	TAsset* ResolvePreviewReference(const UFluxPrimeBaseEntityConfiguration* Config, const FName PreferredSlot)
	{
		if (!IsValid(Config))
		{
			return nullptr;
		}

		TArray<FFluxPrimeConfigReference> References;
		Config->GetConfigurationReferences(References);

		const FFluxPrimeConfigReference* FallbackMatch = nullptr;
		for (const FFluxPrimeConfigReference& Reference : References)
		{
			if (!Reference.Asset.IsValid())
			{
				continue;
			}

			if (Reference.Slot == PreferredSlot)
			{
				if (TAsset* Loaded = Cast<TAsset>(Reference.Asset.TryLoad()))
				{
					return Loaded;
				}
			}
			else if (!FallbackMatch && Reference.ExpectedClass.IsValid())
			{
				if (const UClass* ExpectedClass = Reference.ExpectedClass.TryLoadClass<UObject>())
				{
					if (ExpectedClass->IsChildOf(TAsset::StaticClass()))
					{
						FallbackMatch = &Reference;
					}
				}
			}
		}

		if (FallbackMatch && FallbackMatch->Asset.IsValid())
		{
			return Cast<TAsset>(FallbackMatch->Asset.TryLoad());
		}

		return nullptr;
	}
}

UStaticMesh* UFluxPrimePreviewLibrary::GetPreviewMesh(const UFluxPrimeBaseEntityConfiguration* Config)
{
	if (!IsValid(Config))
	{
		return nullptr;
	}

	if (UStaticMesh* ResolvedMesh = FluxPrimePreviewLibraryPrivate::ResolvePreviewReference<UStaticMesh>(
		Config, FluxPrimePreviewLibraryPrivate::MeshSlot))
	{
		return ResolvedMesh;
	}

	return Config->Mesh.IsNull() ? nullptr : Config->Mesh.LoadSynchronous();
}

UFluxPrimeAnimationData* UFluxPrimePreviewLibrary::GetPreviewAnimationData(const UFluxPrimeBaseEntityConfiguration* Config)
{
	return FluxPrimePreviewLibraryPrivate::ResolvePreviewReference<UFluxPrimeAnimationData>(
		Config, FluxPrimePreviewLibraryPrivate::AnimationSlot);
}

bool UFluxPrimePreviewLibrary::GetPreviewAnimationFrameRangeByState(
	const UFluxPrimeAnimationData* AnimationData,
	const FGameplayTag StateTag,
	float& OutStartFrame,
	float& OutEndFrame)
{
	OutStartFrame = 0.0f;
	OutEndFrame = 0.0f;

	if (!IsValid(AnimationData) || !StateTag.IsValid())
	{
		return false;
	}

	for (const FFluxPrimeAnimationDefinition& Definition : AnimationData->DataAnimations)
	{
		if (Definition.StateTag != StateTag)
		{
			continue;
		}

		if (Definition.AnimationStartFrame < 0 || Definition.AnimationEndFrame < Definition.AnimationStartFrame)
		{
			return false;
		}

		OutStartFrame = static_cast<float>(Definition.AnimationStartFrame);
		OutEndFrame = static_cast<float>(Definition.AnimationEndFrame);
		return true;
	}

	return false;
}

bool UFluxPrimePreviewLibrary::GetPreviewAnimationFrameRangeByIndex(
	const UFluxPrimeAnimationData* AnimationData,
	const int32 AnimationIndex,
	float& OutStartFrame,
	float& OutEndFrame,
	FGameplayTag& OutStateTag)
{
	OutStartFrame = 0.0f;
	OutEndFrame = 0.0f;
	OutStateTag = FGameplayTag();

	if (!IsValid(AnimationData) || !AnimationData->DataAnimations.IsValidIndex(AnimationIndex))
	{
		return false;
	}

	const FFluxPrimeAnimationDefinition& Definition = AnimationData->DataAnimations[AnimationIndex];
	if (Definition.AnimationStartFrame < 0 || Definition.AnimationEndFrame < Definition.AnimationStartFrame)
	{
		return false;
	}

	OutStartFrame = static_cast<float>(Definition.AnimationStartFrame);
	OutEndFrame = static_cast<float>(Definition.AnimationEndFrame);
	OutStateTag = Definition.StateTag;
	return true;
}

bool UFluxPrimePreviewLibrary::ApplyPreviewAnimationCustomData(
	UInstancedStaticMeshComponent* ISMC,
	const int32 InstanceIndex,
	const float StartFrame,
	const float EndFrame,
	const float RealTime,
	const float PreviousStartTime,
	const float PreviousStartFrame,
	const float PreviousEndFrame,
	const bool bMarkRenderStateDirty)
{
	if (!IsValid(ISMC))
	{
		return false;
	}

	if (InstanceIndex < 0 || InstanceIndex >= ISMC->GetInstanceCount())
	{
		return false;
	}

	const int32 Stride = ISMC->NumCustomDataFloats;
	if (Stride < FFluxPrimeAnimationSystem::AnimationCustomDataFloatCount)
	{
		return false;
	}

	const int64 RequiredFloatIndex = static_cast<int64>(InstanceIndex) * Stride +
		FFluxPrimeAnimationSystem::AnimationCustomDataFloatCount;
	if (RequiredFloatIndex > ISMC->PerInstanceSMCustomData.Num())
	{
		return false;
	}

	// Exact order matching FFluxPrimeAnimationSystem::SwitchAnimation (indices 0..5).
	const bool bWritten =
		ISMC->SetCustomDataValue(InstanceIndex, 0, PreviousStartTime, false) &&
		ISMC->SetCustomDataValue(InstanceIndex, 1, PreviousStartFrame, false) &&
		ISMC->SetCustomDataValue(InstanceIndex, 2, PreviousEndFrame, false) &&
		ISMC->SetCustomDataValue(InstanceIndex, 3, RealTime, false) &&
		ISMC->SetCustomDataValue(InstanceIndex, 4, StartFrame, false) &&
		ISMC->SetCustomDataValue(InstanceIndex, 5, EndFrame, bMarkRenderStateDirty);

	return bWritten;
}

bool UFluxPrimePreviewLibrary::ApplyPreviewStateCustomData(
	UInstancedStaticMeshComponent* ISMC,
	const int32 InstanceIndex,
	const UFluxPrimeAnimationData* AnimationData,
	const FGameplayTag StateTag,
	const float RealTime,
	const float PreviousStartTime,
	const float PreviousStartFrame,
	const float PreviousEndFrame,
	const bool bMarkRenderStateDirty)
{
	float StartFrame = 0.0f;
	float EndFrame = 0.0f;
	if (!GetPreviewAnimationFrameRangeByState(AnimationData, StateTag, StartFrame, EndFrame))
	{
		return false;
	}

	return ApplyPreviewAnimationCustomData(
		ISMC,
		InstanceIndex,
		StartFrame,
		EndFrame,
		RealTime,
		PreviousStartTime,
		PreviousStartFrame,
		PreviousEndFrame,
		bMarkRenderStateDirty);
}
