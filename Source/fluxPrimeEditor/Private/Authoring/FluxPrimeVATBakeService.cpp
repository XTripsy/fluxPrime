// Copyright Epic Games, Inc. All Rights Reserved.

#include "Authoring/FluxPrimeVATBakeService.h"

#include "AnimToTextureBPLibrary.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Settings/FluxPrimeEditorSettings.h"

namespace FluxPrimeVATBakePrivate
{
	template <typename TAsset>
	static TAsset* TryLoadSoftAsset(const TSoftObjectPtr<TAsset>& SoftPtr)
	{
		if (SoftPtr.IsNull())
		{
			return nullptr;
		}
		return SoftPtr.LoadSynchronous();
	}
}

FFluxPrimeVATBakeOptions FFluxPrimeVATBakeOptions::FromSettings()
{
	FFluxPrimeVATBakeOptions Options;
	if (const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>())
	{
		Options.LightmapUVIndex = Settings->DefaultVATLightmapUVIndex;
		Options.bGenerateLightmapUVs = Settings->bDefaultVATGenerateLightmapUVs;
		Options.ParameterAssociation = Settings->DefaultVATParameterAssociation;
	}
	return Options;
}

FString FFluxPrimeVATBakeResult::ToSummary() const
{
	TArray<FString> Lines;
	if (bSucceeded)
	{
		Lines.Add(FString::Printf(
			TEXT("VAT bake succeeded. Updated %d material instance(s); marked %d asset(s) dirty."),
			UpdatedMaterialCount,
			DirtyAssets.Num()));
	}
	else
	{
		Lines.Add(TEXT("VAT bake failed:"));
		for (const FString& Error : Errors)
		{
			Lines.Add(TEXT(" - ") + Error);
		}
	}

	if (!Warnings.IsEmpty())
	{
		Lines.Add(TEXT("Warnings:"));
		for (const FString& Warning : Warnings)
		{
			Lines.Add(TEXT(" - ") + Warning);
		}
	}

	return FString::Join(Lines, TEXT("\n"));
}

FFluxPrimeVATBakeResult FFluxPrimeVATBakeService::ValidateForBake(
	const UFluxPrimeAnimationData* DataAsset,
	const FFluxPrimeVATBakeOptions& Options,
	const bool bRequireEditorWorld)
{
	FFluxPrimeVATBakeResult Result;

	if (GEditor && GEditor->PlayWorld)
	{
		Result.Errors.Add(TEXT("Stop PIE before baking VAT assets."));
	}

	if (bRequireEditorWorld && (!GEditor || !GEditor->GetEditorWorldContext().World()))
	{
		Result.Errors.Add(TEXT("An active Editor World is required to bake VAT assets."));
	}

	if (!DataAsset)
	{
		Result.Errors.Add(TEXT("Animation DataAsset is null."));
		Result.bSucceeded = false;
		return Result;
	}

	USkeletalMesh* SkeletalMesh = FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->SkeletalMesh);
	int32 RawBoneCount = 0;
	if (!SkeletalMesh)
	{
		Result.Errors.Add(TEXT("SkeletalMesh is not assigned or could not be loaded on the Animation DataAsset."));
	}
	else
	{
		if (!SkeletalMesh->GetSkeleton())
		{
			Result.Errors.Add(FString::Printf(
				TEXT("SkeletalMesh '%s' has no valid Skeleton."),
				*SkeletalMesh->GetName()));
		}
		if (!SkeletalMesh->IsValidLODIndex(DataAsset->SkeletalLODIndex))
		{
			Result.Errors.Add(FString::Printf(
				TEXT("SkeletalLODIndex %d is invalid for SkeletalMesh '%s'."),
				DataAsset->SkeletalLODIndex,
				*SkeletalMesh->GetName()));
		}

		const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();
		RawBoneCount = RefSkeleton.GetRawBoneNum();

		if (DataAsset->AttachToSocket.IsValid() && !DataAsset->AttachToSocket.IsNone())
		{
			const int32 RawBoneIndex = RefSkeleton.FindRawBoneIndex(DataAsset->AttachToSocket);
			if (RawBoneIndex == INDEX_NONE)
			{
				Result.Errors.Add(FString::Printf(
					TEXT("AttachToSocket '%s' was not found in the raw bone list of SkeletalMesh '%s'."),
					*DataAsset->AttachToSocket.ToString(),
					*SkeletalMesh->GetName()));
			}
		}
	}

	UStaticMesh* StaticMesh = FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->StaticMesh);
	if (!StaticMesh)
	{
		Result.Errors.Add(TEXT("StaticMesh is not assigned or could not be loaded on the Animation DataAsset."));
	}
	else if (!StaticMesh->IsSourceModelValid(DataAsset->StaticLODIndex))
	{
		Result.Errors.Add(FString::Printf(
			TEXT("StaticLODIndex %d is invalid for StaticMesh '%s'."),
			DataAsset->StaticLODIndex,
			*StaticMesh->GetName()));
	}

	if (Options.bConfigureLightmapIndex)
	{
		if (Options.LightmapUVIndex < 0 || Options.LightmapUVIndex >= MAX_STATIC_TEXCOORDS)
		{
			Result.Errors.Add(FString::Printf(
				TEXT("LightmapUVIndex %d must be between 0 and %d."),
				Options.LightmapUVIndex,
				MAX_STATIC_TEXCOORDS - 1));
		}
		else if (Options.bGenerateLightmapUVs && DataAsset->UVChannel == Options.LightmapUVIndex)
		{
			Result.Errors.Add(FString::Printf(
				TEXT("StaticMesh UVChannel (%d) conflicts with LightmapUVIndex (%d). Choose distinct UV channels."),
				DataAsset->UVChannel,
				Options.LightmapUVIndex));
		}
	}

	int32 ValidAnimSequenceCount = 0;
	for (int32 Index = 0; Index < DataAsset->AnimSequences.Num(); ++Index)
	{
		const FAnimToTextureAnimSequenceInfo& SeqInfo = DataAsset->AnimSequences[Index];
		if (!SeqInfo.bEnabled || !SeqInfo.AnimSequence)
		{
			continue;
		}

		const UAnimSequence* AnimSequence = SeqInfo.AnimSequence;
		if (SkeletalMesh && SkeletalMesh->GetSkeleton() &&
			!SkeletalMesh->GetSkeleton()->IsCompatibleForEditor(AnimSequence->GetSkeleton()))
		{
			Result.Errors.Add(FString::Printf(
				TEXT("AnimSequences[%d] ('%s') is not compatible with SkeletalMesh '%s'."),
				Index,
				*AnimSequence->GetName(),
				*SkeletalMesh->GetName()));
		}

		if (SeqInfo.bUseCustomRange)
		{
			const int32 MaxFrameIndex = AnimSequence->GetNumberOfSampledKeys() - 1;
			if (SeqInfo.StartFrame < 0 || SeqInfo.EndFrame > MaxFrameIndex || SeqInfo.EndFrame < SeqInfo.StartFrame)
			{
				Result.Errors.Add(FString::Printf(
					TEXT("AnimSequences[%d] ('%s') has invalid custom frame range [%d, %d] (valid range: 0..%d)."),
					Index,
					*AnimSequence->GetName(),
					SeqInfo.StartFrame,
					SeqInfo.EndFrame,
					MaxFrameIndex));
			}
		}

		++ValidAnimSequenceCount;
	}

	if (ValidAnimSequenceCount == 0)
	{
		Result.Errors.Add(TEXT("At least one enabled AnimSequence must be assigned on the Animation DataAsset."));
	}

	if (DataAsset->Mode == EAnimToTextureMode::Bone)
	{
		if (!FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->BonePositionTexture))
		{
			Result.Errors.Add(TEXT("BonePositionTexture is not assigned or could not be loaded."));
		}
		if (!FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->BoneRotationTexture))
		{
			Result.Errors.Add(TEXT("BoneRotationTexture is not assigned or could not be loaded."));
		}
		if (!FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->BoneWeightTexture))
		{
			Result.Errors.Add(TEXT("BoneWeightTexture is not assigned or could not be loaded."));
		}
		if (SkeletalMesh && DataAsset->Precision == EAnimToTexturePrecision::EightBits && RawBoneCount > 256)
		{
			Result.Errors.Add(FString::Printf(
				TEXT("EightBits precision supports at most 256 bones (SkeletalMesh '%s' has %d raw bones). Switch Precision to SixteenBits."),
				*SkeletalMesh->GetName(),
				RawBoneCount));
		}
	}
	else if (DataAsset->Mode == EAnimToTextureMode::Vertex)
	{
		if (!FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->VertexPositionTexture))
		{
			Result.Errors.Add(TEXT("VertexPositionTexture is not assigned or could not be loaded."));
		}
		if (!FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->VertexNormalTexture))
		{
			Result.Errors.Add(TEXT("VertexNormalTexture is not assigned or could not be loaded."));
		}
	}

	const TArray<TSoftObjectPtr<UMaterialInstanceConstant>>& TargetMaterials =
		!Options.TargetMaterialOverrides.IsEmpty() ? Options.TargetMaterialOverrides : DataAsset->TargetMaterialInstances;

	if (TargetMaterials.IsEmpty())
	{
		Result.Errors.Add(TEXT("Assign at least one Target Material Instance in TargetMaterialInstances before baking."));
	}
	else
	{
		for (int32 Index = 0; Index < TargetMaterials.Num(); ++Index)
		{
			const TSoftObjectPtr<UMaterialInstanceConstant>& TargetPtr = TargetMaterials[Index];
			if (TargetPtr.IsNull())
			{
				Result.Errors.Add(FString::Printf(TEXT("TargetMaterialInstances[%d] is empty."), Index));
				continue;
			}

			UMaterialInstanceConstant* MaterialInstance = TargetPtr.LoadSynchronous();
			if (!MaterialInstance)
			{
				Result.Errors.Add(FString::Printf(
					TEXT("TargetMaterialInstances[%d] ('%s') could not be loaded."),
					Index,
					*TargetPtr.ToString()));
				continue;
			}

			if (!MaterialInstance->Parent || !MaterialInstance->GetBaseMaterial())
			{
				Result.Errors.Add(FString::Printf(
					TEXT("Target Material Instance '%s' has no valid parent material. Assign a parent material (e.g. /fluxPrime/VAT-BaseMaterial/M_BaseBone) before baking."),
					*MaterialInstance->GetName()));
			}
		}
	}

	Result.bSucceeded = Result.Errors.IsEmpty();
	return Result;
}

int32 FFluxPrimeVATBakeService::EnsureUVChannelsForLightmap(
	UStaticMesh* StaticMesh,
	const int32 LODIndex,
	const int32 LightmapUVIndex)
{
	if (!StaticMesh || LightmapUVIndex < 0 || LightmapUVIndex >= MAX_STATIC_TEXCOORDS ||
		!StaticMesh->IsSourceModelValid(LODIndex))
	{
		return 0;
	}

	int32 AddedChannels = 0;
	while (StaticMesh->GetNumUVChannels(LODIndex) <= LightmapUVIndex)
	{
		if (!StaticMesh->AddUVChannel(LODIndex))
		{
			break;
		}
		++AddedChannels;
	}
	return AddedChannels;
}

FFluxPrimeVATBakeResult FFluxPrimeVATBakeService::BakeVAT(
	UFluxPrimeAnimationData* DataAsset,
	const FFluxPrimeVATBakeOptions& Options)
{
	FFluxPrimeVATBakeResult Result = ValidateForBake(DataAsset, Options, /*bRequireEditorWorld=*/true);
	if (!Result.bSucceeded)
	{
		return Result;
	}

	UStaticMesh* StaticMesh = FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->StaticMesh);
	const TArray<TSoftObjectPtr<UMaterialInstanceConstant>>& TargetMaterials =
		!Options.TargetMaterialOverrides.IsEmpty() ? Options.TargetMaterialOverrides : DataAsset->TargetMaterialInstances;

	TArray<UMaterialInstanceConstant*> ResolvedMaterials;
	ResolvedMaterials.Reserve(TargetMaterials.Num());
	for (const TSoftObjectPtr<UMaterialInstanceConstant>& TargetPtr : TargetMaterials)
	{
		if (UMaterialInstanceConstant* MaterialInstance = TargetPtr.LoadSynchronous())
		{
			ResolvedMaterials.Add(MaterialInstance);
		}
	}

	// Step 1: Configure lightmap UVs (or preserve mesh-wide LightMapCoordinateIndex on reduced LODs).
	if (Options.bConfigureLightmapIndex)
	{
		// Work around UE 5.6 SetLightMapIndex off-by-one before calling SetLightMapIndex.
		EnsureUVChannelsForLightmap(StaticMesh, DataAsset->StaticLODIndex, Options.LightmapUVIndex);
		if (!UAnimToTextureBPLibrary::SetLightMapIndex(
			StaticMesh,
			DataAsset->StaticLODIndex,
			Options.LightmapUVIndex,
			Options.bGenerateLightmapUVs))
		{
			Result.bSucceeded = false;
			Result.Errors.Add(FString::Printf(
				TEXT("SetLightMapIndex failed for StaticMesh '%s' (LOD %d, LightmapUVIndex %d)."),
				*GetNameSafe(StaticMesh),
				DataAsset->StaticLODIndex,
				Options.LightmapUVIndex));
			return Result;
		}
	}
	else if (StaticMesh->IsSourceModelValid(DataAsset->StaticLODIndex))
	{
		StaticMesh->GetSourceModel(DataAsset->StaticLODIndex).BuildSettings.bGenerateLightmapUVs = false;
		EnsureUVChannelsForLightmap(StaticMesh, DataAsset->StaticLODIndex, DataAsset->UVChannel);
	}

	// Step 2: Bake textures via UE 5.6 AnimToTextureEditor.
	if (!UAnimToTextureBPLibrary::AnimationToTexture(DataAsset))
	{
		Result.bSucceeded = false;
		Result.Errors.Add(FString::Printf(
			TEXT("UAnimToTextureBPLibrary::AnimationToTexture failed for '%s'. See LogAnimToTextureEditor for details."),
			*GetNameSafe(DataAsset)));
		return Result;
	}

	// Step 3: Re-sync DataAnimations clip ranges and push baked parameters into target Material Instances.
	TArray<int32> OutOfRangeEntries;
	DataAsset->SyncDataAnimationsFromClips(&OutOfRangeEntries);
	for (const int32 EntryIndex : OutOfRangeEntries)
	{
		const int32 AnimIndex = DataAsset->DataAnimations.IsValidIndex(EntryIndex)
			? DataAsset->DataAnimations[EntryIndex].AnimationIndex
			: INDEX_NONE;
		Result.Warnings.Add(FString::Printf(
			TEXT("DataAnimations[%d] references AnimationIndex %d outside baked Animations (count %d); frames reset to 0."),
			EntryIndex,
			AnimIndex,
			DataAsset->Animations.Num()));
	}

	for (UMaterialInstanceConstant* MaterialInstance : ResolvedMaterials)
	{
		UAnimToTextureBPLibrary::UpdateMaterialInstanceFromDataAsset(DataAsset, MaterialInstance, Options.ParameterAssociation);
		++Result.UpdatedMaterialCount;
	}

	// Step 4: Explicitly mark all modified assets dirty (AnimToTextureBPLibrary skips textures & StaticMesh).
	auto MarkDirtyAndRecord = [&Result](UObject* Asset)
	{
		if (Asset)
		{
			Asset->MarkPackageDirty();
			Result.DirtyAssets.AddUnique(Asset);
		}
	};

	MarkDirtyAndRecord(DataAsset);
	MarkDirtyAndRecord(StaticMesh);
	if (DataAsset->Mode == EAnimToTextureMode::Bone)
	{
		MarkDirtyAndRecord(FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->BonePositionTexture));
		MarkDirtyAndRecord(FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->BoneRotationTexture));
		MarkDirtyAndRecord(FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->BoneWeightTexture));
	}
	else if (DataAsset->Mode == EAnimToTextureMode::Vertex)
	{
		MarkDirtyAndRecord(FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->VertexPositionTexture));
		MarkDirtyAndRecord(FluxPrimeVATBakePrivate::TryLoadSoftAsset(DataAsset->VertexNormalTexture));
	}
	for (UMaterialInstanceConstant* MaterialInstance : ResolvedMaterials)
	{
		MarkDirtyAndRecord(MaterialInstance);
	}

	Result.bSucceeded = true;
	return Result;
}
