// Copyright Epic Games, Inc. All Rights Reserved.

#include "Authoring/FluxPrimeVATLODService.h"

#include "AnimToTextureDataAsset.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Authoring/FluxPrimeAuthoringService.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "HAL/FileManager.h"
#include "IMeshReductionInterfaces.h"
#include "IMeshReductionManagerModule.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "MeshUtilities.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "OverlappingCorners.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshOperations.h"
#include "StaticMeshResources.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"

namespace FluxPrimeVATLODPrivate
{
	static constexpr float MinScreenSizeMonotonicDelta = 0.0001f;
	static constexpr float SafeScreenSizeStep = 0.0002f;

	static void SanitizeMonotonicScreenSizes(TArray<float>& InOutScreenSizes)
	{
		const int32 Count = InOutScreenSizes.Num();
		if (Count <= 0)
		{
			return;
		}

		const float MinLOD0Size = (Count > 1)
			? (static_cast<float>(Count - 1) * SafeScreenSizeStep + 0.001f)
			: 0.0f;

		if (!FMath::IsFinite(InOutScreenSizes[0]) || InOutScreenSizes[0] <= 0.0f)
		{
			InOutScreenSizes[0] = 1.0f;
		}
		InOutScreenSizes[0] = FMath::Max(InOutScreenSizes[0], MinLOD0Size);

		for (int32 Index = 1; Index < Count; ++Index)
		{
			float Raw = InOutScreenSizes[Index];
			if (!FMath::IsFinite(Raw) || Raw < 0.0f)
			{
				Raw = InOutScreenSizes[Index - 1] * 0.5f;
			}
			const float MaxAllowed = InOutScreenSizes[Index - 1] - SafeScreenSizeStep;
			const float MinRemaining = static_cast<float>(Count - 1 - Index) * SafeScreenSizeStep;
			InOutScreenSizes[Index] = FMath::Clamp(Raw, MinRemaining, FMath::Max(MinRemaining, MaxAllowed));
		}
	}

	static int32 GetEffectiveStaticMeshLODCount(const UStaticMesh* StaticMesh)
	{
		if (!StaticMesh)
		{
			return 0;
		}
		return FMath::Max(StaticMesh->GetNumLODs(), StaticMesh->GetNumSourceModels());
	}

	template <typename TAsset>
	static TAsset* TryLoadSoftAsset(const TSoftObjectPtr<TAsset>& SoftPtr)
	{
		if (SoftPtr.IsNull())
		{
			return nullptr;
		}
		return SoftPtr.LoadSynchronous();
	}

	static FString DeriveEntityBaseName(const UFluxPrimeAnimationData* DataAsset)
	{
		if (!DataAsset)
		{
			return FString();
		}

		FString BaseName = DataAsset->GetName();
		if (BaseName.StartsWith(TEXT("DA_")))
		{
			BaseName.RightChopInline(3);
		}
		if (BaseName.EndsWith(TEXT("_VAT")))
		{
			BaseName.LeftChopInline(4);
		}
		if (BaseName.IsEmpty())
		{
			BaseName = DataAsset->GetName();
		}
		return BaseName;
	}

	static FString ResolveVATRootFolder(const UFluxPrimeAnimationData* DataAsset)
	{
		if (!DataAsset)
		{
			return FString();
		}

		if (!DataAsset->BonePositionTexture.IsNull())
		{
			const FString PosPackage = DataAsset->BonePositionTexture.ToSoftObjectPath().GetLongPackageName();
			if (!PosPackage.IsEmpty())
			{
				return FPackageName::GetLongPackagePath(PosPackage);
			}
		}

		const FString DataAssetFolder = FPackageName::GetLongPackagePath(DataAsset->GetOutermost()->GetName());
		const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>();
		const bool bUseSubfolder = Settings ? Settings->bDefaultVATUseSubfolder : true;
		return bUseSubfolder ? (DataAssetFolder / TEXT("VAT")) : DataAssetFolder;
	}

	static bool IsWritableGamePackagePath(const FString& LongPackageName, FString& OutError)
	{
		if (!LongPackageName.StartsWith(TEXT("/Game/")) || !FPackageName::IsValidLongPackageName(LongPackageName))
		{
			OutError = FString::Printf(TEXT("Destination '%s' must be a valid package under /Game/."), *LongPackageName);
			return false;
		}

		const FString AssetFilename = FPackageName::LongPackageNameToFilename(
			LongPackageName,
			FPackageName::GetAssetPackageExtension());
		if (IFileManager::Get().FileExists(*AssetFilename) && IFileManager::Get().IsReadOnly(*AssetFilename))
		{
			OutError = FString::Printf(TEXT("Asset file '%s' is read-only."), *AssetFilename);
			return false;
		}

		FString Directory = FPaths::GetPath(AssetFilename);
		while (!IFileManager::Get().DirectoryExists(*Directory) && !Directory.IsEmpty())
		{
			const FString Parent = FPaths::GetPath(Directory);
			if (Parent == Directory)
			{
				break;
			}
			Directory = Parent;
		}
		if (Directory.IsEmpty() || IFileManager::Get().IsReadOnly(*Directory))
		{
			OutError = FString::Printf(TEXT("Destination directory for '%s' is not writable."), *LongPackageName);
			return false;
		}

		return true;
	}

	static UObject* TryLoadExistingAssetAtPackage(const FString& LongPackageName, const FString& AssetName)
	{
		const FString ObjectPath = LongPackageName + TEXT(".") + AssetName;
		if (UObject* InMemory = FindObject<UObject>(nullptr, *ObjectPath))
		{
			return InMemory;
		}
		if (FindPackage(nullptr, *LongPackageName) || FPackageName::DoesPackageExist(LongPackageName))
		{
			return StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath);
		}
		return nullptr;
	}

	static bool ValidateOrInspectProvisionPath(
		const FString& FolderPath,
		const FString& AssetName,
		UClass* ExpectedClass,
		FString& OutError)
	{
		const FString LongPackageName = FolderPath / AssetName;
		if (!IsWritableGamePackagePath(LongPackageName, OutError))
		{
			return false;
		}

		if (FindPackage(nullptr, *LongPackageName) || FPackageName::DoesPackageExist(LongPackageName))
		{
			UObject* Existing = TryLoadExistingAssetAtPackage(LongPackageName, AssetName);
			if (!Existing)
			{
				OutError = FString::Printf(
					TEXT("Existing package '%s' could not be loaded as '%s'."),
					*LongPackageName,
					*GetNameSafe(ExpectedClass));
				return false;
			}
			if (!Existing->IsA(ExpectedClass))
			{
				OutError = FString::Printf(
					TEXT("Destination '%s' already contains '%s' instead of expected '%s'."),
					*LongPackageName,
					*Existing->GetClass()->GetName(),
					*GetNameSafe(ExpectedClass));
				return false;
			}
		}

		return true;
	}

	static int32 GetStaticMeshLOD0SectionCount(const UStaticMesh* StaticMesh)
	{
		if (!StaticMesh)
		{
			return 0;
		}

		int32 SectionCount = StaticMesh->GetNumSections(0);
		if (StaticMesh->IsMeshDescriptionValid(0))
		{
			if (const FMeshDescription* MeshDescription = StaticMesh->GetMeshDescription(0))
			{
				SectionCount = FMath::Max(SectionCount, MeshDescription->PolygonGroups().Num());
			}
		}
		return SectionCount;
	}

	static bool ShouldPreserveCustomLODGeometry(
		const UStaticMesh* StaticMesh,
		const int32 LODIndex,
		const FFluxPrimeVATLODSettings& LODEntry)
	{
		return StaticMesh &&
			LODIndex > 0 &&
			FMath::IsNearlyEqual(LODEntry.PercentTriangles, 1.0f, KINDA_SMALL_NUMBER) &&
			StaticMesh->IsSourceModelValid(LODIndex) &&
			StaticMesh->IsMeshDescriptionValid(LODIndex);
	}

	static bool IsAnimToTextureParameterName(const FName ParameterName)
	{
		return ParameterName == AnimToTextureParamNames::Frame ||
			ParameterName == AnimToTextureParamNames::AutoPlay ||
			ParameterName == AnimToTextureParamNames::StartFrame ||
			ParameterName == AnimToTextureParamNames::EndFrame ||
			ParameterName == AnimToTextureParamNames::SampleRate ||
			ParameterName == AnimToTextureParamNames::NumFrames ||
			ParameterName == AnimToTextureParamNames::MinBBox ||
			ParameterName == AnimToTextureParamNames::SizeBBox ||
			ParameterName == AnimToTextureParamNames::NumBones ||
			ParameterName == AnimToTextureParamNames::RowsPerFrame ||
			ParameterName == AnimToTextureParamNames::BoneWeightRowsPerFrame ||
			ParameterName == AnimToTextureParamNames::VertexPositionTexture ||
			ParameterName == AnimToTextureParamNames::VertexNormalTexture ||
			ParameterName == AnimToTextureParamNames::BonePositionTexture ||
			ParameterName == AnimToTextureParamNames::BoneRotationTexture ||
			ParameterName == AnimToTextureParamNames::BoneWeightsTexture ||
			ParameterName == AnimToTextureParamNames::UseUV0 ||
			ParameterName == AnimToTextureParamNames::UseUV1 ||
			ParameterName == AnimToTextureParamNames::UseUV2 ||
			ParameterName == AnimToTextureParamNames::UseUV3 ||
			ParameterName == AnimToTextureParamNames::UseTwoInfluences ||
			ParameterName == AnimToTextureParamNames::UseFourInfluences;
	}

	static UMaterialInterface* ResolveStaticLODBaseMaterial(
		const UFluxPrimeAnimationData* DataAsset,
		FString& OutResolvedPath)
	{
		OutResolvedPath.Reset();
		if (!DataAsset)
		{
			return nullptr;
		}

		if (!DataAsset->StaticLODBaseMaterial.IsNull())
		{
			OutResolvedPath = DataAsset->StaticLODBaseMaterial.ToString();
			return DataAsset->StaticLODBaseMaterial.LoadSynchronous();
		}

		if (const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>())
		{
			if (!Settings->DefaultStaticLODBaseMaterial.IsNull())
			{
				OutResolvedPath = Settings->DefaultStaticLODBaseMaterial.ToString();
				return Settings->DefaultStaticLODBaseMaterial.LoadSynchronous();
			}
		}

		return nullptr;
	}

	struct FSourceModelSnapshot
	{
		FMeshBuildSettings BuildSettings;
		FMeshReductionSettings ReductionSettings;
		FPerPlatformFloat ScreenSize;
		bool bHasMeshDescription = false;
		FMeshDescription MeshDescription;
	};

	struct FStaticMeshSnapshot
	{
		uint8 bAutoComputeLODScreenSize = 1;
		int32 LightMapCoordinateIndex = 0;
		FVector PositiveBoundsExtension = FVector::ZeroVector;
		FVector NegativeBoundsExtension = FVector::ZeroVector;
		TArray<FStaticMaterial> StaticMaterials;
		FMeshSectionInfoMap SectionInfoMap;
		TArray<FSourceModelSnapshot> SourceModels;

		void Capture(const UStaticMesh* StaticMesh)
		{
			if (!StaticMesh)
			{
				return;
			}
			bAutoComputeLODScreenSize = StaticMesh->bAutoComputeLODScreenSize;
			LightMapCoordinateIndex = StaticMesh->GetLightMapCoordinateIndex();
			PositiveBoundsExtension = StaticMesh->GetPositiveBoundsExtension();
			NegativeBoundsExtension = StaticMesh->GetNegativeBoundsExtension();
			StaticMaterials = StaticMesh->GetStaticMaterials();
			SectionInfoMap.CopyFrom(StaticMesh->GetSectionInfoMap());

			const int32 NumModels = StaticMesh->GetNumSourceModels();
			SourceModels.SetNum(NumModels);
			for (int32 Index = 0; Index < NumModels; ++Index)
			{
				const FStaticMeshSourceModel& Src = StaticMesh->GetSourceModel(Index);
				FSourceModelSnapshot& Dst = SourceModels[Index];
				Dst.BuildSettings = Src.BuildSettings;
				Dst.ReductionSettings = Src.ReductionSettings;
				Dst.ScreenSize = Src.ScreenSize;
				Dst.bHasMeshDescription = StaticMesh->IsMeshDescriptionValid(Index) &&
					StaticMesh->CloneMeshDescription(Index, Dst.MeshDescription);
			}
		}

		void Restore(UStaticMesh* StaticMesh) const
		{
			if (!StaticMesh || SourceModels.IsEmpty())
			{
				return;
			}

			StaticMesh->Modify();
			StaticMesh->SetNumSourceModels(SourceModels.Num());
			for (int32 Index = 0; Index < SourceModels.Num(); ++Index)
			{
				FStaticMeshSourceModel& Dst = StaticMesh->GetSourceModel(Index);
				const FSourceModelSnapshot& Src = SourceModels[Index];
				Dst.BuildSettings = Src.BuildSettings;
				Dst.ReductionSettings = Src.ReductionSettings;
				Dst.ScreenSize = Src.ScreenSize;
				if (Src.bHasMeshDescription)
				{
					FMeshDescription Copy = Src.MeshDescription;
					StaticMesh->CreateMeshDescription(Index, MoveTemp(Copy));
					StaticMesh->CommitMeshDescription(Index);
				}
				else
				{
					StaticMesh->ClearMeshDescription(Index);
				}
			}

			StaticMesh->bAutoComputeLODScreenSize = bAutoComputeLODScreenSize;
			StaticMesh->SetLightMapCoordinateIndex(LightMapCoordinateIndex);
			StaticMesh->SetPositiveBoundsExtension(PositiveBoundsExtension);
			StaticMesh->SetNegativeBoundsExtension(NegativeBoundsExtension);
			StaticMesh->SetStaticMaterials(StaticMaterials);
			StaticMesh->GetSectionInfoMap().CopyFrom(SectionInfoMap);
			StaticMesh->CalculateExtendedBounds();
			StaticMesh->PostEditChange();
		}
	};

	struct FAnimationDataSnapshot
	{
		int32 NumFrames = 0;
		int32 NumBones = 0;
		int32 BoneRowsPerFrame = 1;
		int32 BoneWeightRowsPerFrame = 1;
		FVector3f BoneMinBBox = FVector3f::ZeroVector;
		FVector3f BoneSizeBBox = FVector3f::ZeroVector;
		TArray<FAnimToTextureAnimInfo> Animations;
		TArray<FFluxPrimeAnimationDefinition> DataAnimations;
		TArray<FFluxPrimeVATLODSettings> LODSettings;

		void Capture(const UFluxPrimeAnimationData* DataAsset)
		{
			if (!DataAsset)
			{
				return;
			}
			NumFrames = DataAsset->NumFrames;
			NumBones = DataAsset->NumBones;
			BoneRowsPerFrame = DataAsset->BoneRowsPerFrame;
			BoneWeightRowsPerFrame = DataAsset->BoneWeightRowsPerFrame;
			BoneMinBBox = DataAsset->BoneMinBBox;
			BoneSizeBBox = DataAsset->BoneSizeBBox;
			Animations = DataAsset->Animations;
			DataAnimations = DataAsset->DataAnimations;
			LODSettings = DataAsset->LODSettings;
		}

		void Restore(UFluxPrimeAnimationData* DataAsset) const
		{
			if (!DataAsset)
			{
				return;
			}
			DataAsset->Modify();
			DataAsset->NumFrames = NumFrames;
			DataAsset->NumBones = NumBones;
			DataAsset->BoneRowsPerFrame = BoneRowsPerFrame;
			DataAsset->BoneWeightRowsPerFrame = BoneWeightRowsPerFrame;
			DataAsset->BoneMinBBox = BoneMinBBox;
			DataAsset->BoneSizeBBox = BoneSizeBBox;
			DataAsset->Animations = Animations;
			DataAsset->DataAnimations = DataAnimations;
			DataAsset->LODSettings = LODSettings;
		}
	};

	static void CopyBakedBoneMetadata(const UFluxPrimeAnimationData* Source, UFluxPrimeAnimationData* Destination)
	{
		if (!Source || !Destination)
		{
			return;
		}
		Destination->NumFrames = Source->NumFrames;
		Destination->NumBones = Source->NumBones;
		Destination->BoneRowsPerFrame = Source->BoneRowsPerFrame;
		Destination->BoneWeightRowsPerFrame = Source->BoneWeightRowsPerFrame;
		Destination->BoneMinBBox = Source->BoneMinBBox;
		Destination->BoneSizeBBox = Source->BoneSizeBBox;
		Destination->Animations = Source->Animations;
	}

	static FName ResolveDefaultAlbedoParameterName()
	{
		if (const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>())
		{
			if (!Settings->DefaultVATAlbedoParameterName.IsNone())
			{
				return Settings->DefaultVATAlbedoParameterName;
			}
		}
		return FName(TEXT("Texture"));
	}

	static bool TryApplyGlobalTextureParameter(
		UMaterialInstanceConstant* MI,
		const FName ParameterName,
		UTexture2D* Texture)
	{
		if (!MI || !Texture || ParameterName.IsNone() || !MI->Parent || !MI->GetBaseMaterial())
		{
			return false;
		}

		TArray<FMaterialParameterInfo> TextureInfos;
		TArray<FGuid> TextureGuids;
		MI->GetAllTextureParameterInfo(TextureInfos, TextureGuids);
		const FMaterialParameterInfo* Match = TextureInfos.FindByPredicate([ParameterName](const FMaterialParameterInfo& Info)
		{
			return Info.Association == EMaterialParameterAssociation::GlobalParameter && Info.Name == ParameterName;
		});
		if (!Match)
		{
			return false;
		}

		MI->Modify();
		MI->SetTextureParameterValueEditorOnly(*Match, Texture);
		MI->PostEditChange();
		MI->MarkPackageDirty();
		return true;
	}

	static int32 GetSkeletalMeshLODSectionCount(const USkeletalMesh* SkeletalMesh, const int32 LODIndex)
	{
		if (!SkeletalMesh || LODIndex < 0)
		{
			return 0;
		}

		int32 SectionCount = 0;
		if (const FSkeletalMeshModel* ImportedModel = SkeletalMesh->GetImportedModel())
		{
			if (ImportedModel->LODModels.IsValidIndex(LODIndex))
			{
				SectionCount = FMath::Max(SectionCount, ImportedModel->LODModels[LODIndex].Sections.Num());
			}
		}
		if (const FSkeletalMeshRenderData* RenderData = SkeletalMesh->GetResourceForRendering())
		{
			if (RenderData->LODRenderData.IsValidIndex(LODIndex))
			{
				SectionCount = FMath::Max(SectionCount, RenderData->LODRenderData[LODIndex].RenderSections.Num());
			}
		}
		return SectionCount;
	}
}

FString FFluxPrimeVATLODResult::ToSummary() const
{
	TArray<FString> Lines;
	if (bSucceeded)
	{
		if (bUsedSingleLODFallback)
		{
			Lines.Add(FString::Printf(
				TEXT("VAT single-LOD bake succeeded (LODSettings empty). Updated %d material instance(s); marked %d asset(s) dirty."),
				UpdatedMaterialCount,
				DirtyAssets.Num()));
		}
		else
		{
			Lines.Add(FString::Printf(
				TEXT("Multi-LOD VAT build & bake succeeded. Built %d LOD(s), baked %d VAT LOD(s), updated %d material instance(s), created %d asset(s), marked %d asset(s) dirty."),
				BuiltLODCount,
				BakedVATLODCount,
				UpdatedMaterialCount,
				CreatedAssets.Num(),
				DirtyAssets.Num()));
		}
	}
	else
	{
		Lines.Add(TEXT("Multi-LOD VAT build & bake failed:"));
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

	if (!RemainingPaths.IsEmpty())
	{
		Lines.Add(TEXT("Remaining partial assets:"));
		for (const FString& Path : RemainingPaths)
		{
			Lines.Add(TEXT(" - ") + Path);
		}
	}

	return FString::Join(Lines, TEXT("\n"));
}

FFluxPrimeVATLODMeshInspection FFluxPrimeVATLODService::InspectMeshLODCounts(const UFluxPrimeAnimationData* DataAsset)
{
	FFluxPrimeVATLODMeshInspection Info;
	if (!DataAsset)
	{
		return Info;
	}

	if (const UStaticMesh* StaticMesh = FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->StaticMesh))
	{
		Info.StaticMeshLODCount = FluxPrimeVATLODPrivate::GetEffectiveStaticMeshLODCount(StaticMesh);
	}

	if (const USkeletalMesh* SkeletalMesh = FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->SkeletalMesh))
	{
		Info.SkeletalMeshLODCount = SkeletalMesh->GetLODNum();
	}

	Info.bHasMultiLODSource = (Info.StaticMeshLODCount > 1) || (Info.SkeletalMeshLODCount > 1);
	Info.bStaticSkeletalLODCountMismatch =
		(Info.StaticMeshLODCount > 0) &&
		(Info.SkeletalMeshLODCount > 0) &&
		(Info.StaticMeshLODCount != Info.SkeletalMeshLODCount);
	Info.bStaticSingleWhileSkeletalMulti = (Info.StaticMeshLODCount <= 1) && (Info.SkeletalMeshLODCount > 1);
	return Info;
}

bool FFluxPrimeVATLODService::PopulateLODSettingsFromMesh(
	UFluxPrimeAnimationData* DataAsset,
	TArray<FString>& OutWarnings,
	FString& OutError)
{
	OutError.Reset();
	if (!DataAsset)
	{
		OutError = TEXT("Animation DataAsset is null.");
		return false;
	}

	const UStaticMesh* StaticMesh = FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->StaticMesh);
	const USkeletalMesh* SkeletalMesh = FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->SkeletalMesh);
	const int32 StaticLODCount = FluxPrimeVATLODPrivate::GetEffectiveStaticMeshLODCount(StaticMesh);
	const int32 SkeletalLODCount = SkeletalMesh ? SkeletalMesh->GetLODNum() : 0;

	if (StaticLODCount <= 0 && SkeletalLODCount <= 0)
	{
		OutError = TEXT("Neither StaticMesh nor SkeletalMesh has any valid LODs to populate LODSettings.");
		return false;
	}

	const bool bUseStaticMesh = (StaticLODCount > 1) || (SkeletalLODCount <= 1 && StaticLODCount > 0);
	const int32 RawCount = bUseStaticMesh ? StaticLODCount : SkeletalLODCount;
	const int32 TargetCount = FMath::Clamp(RawCount, 1, MAX_STATIC_MESH_LODS);

	if (RawCount > MAX_STATIC_MESH_LODS)
	{
		OutWarnings.Add(FString::Printf(
			TEXT("Source mesh has %d LODs; clamped populated LODSettings to MAX_STATIC_MESH_LODS (%d)."),
			RawCount,
			MAX_STATIC_MESH_LODS));
	}

	if (StaticLODCount > 0 && SkeletalLODCount > 0 && StaticLODCount != SkeletalLODCount)
	{
		if (bUseStaticMesh)
		{
			OutWarnings.Add(FString::Printf(
				TEXT("StaticMesh has %d LODs while SkeletalMesh has %d LODs; populated LODSettings from StaticMesh."),
				StaticLODCount,
				SkeletalLODCount));
		}
		else
		{
			OutWarnings.Add(FString::Printf(
				TEXT("StaticMesh currently has only %d LOD while SkeletalMesh has %d LODs; populated LODSettings from SkeletalMesh. Set PercentTriangles < 1.0 on LOD 1..N to reduce from LOD 0, or mirror SkeletalMesh LODs via Create Entity Draft."),
				StaticLODCount,
				SkeletalLODCount));
		}
	}

	TArray<float> RawScreenSizes;
	RawScreenSizes.Reserve(TargetCount);
	for (int32 LODIndex = 0; LODIndex < TargetCount; ++LODIndex)
	{
		float ScreenSize = (LODIndex == 0) ? 1.0f : (1.0f / static_cast<float>(1 << FMath::Min(LODIndex, 10)));
		if (bUseStaticMesh && StaticMesh)
		{
			if (StaticMesh->IsSourceModelValid(LODIndex))
			{
				const float SourceScreenSize = StaticMesh->GetSourceModel(LODIndex).ScreenSize.Default;
				if (SourceScreenSize > 0.0f)
				{
					ScreenSize = SourceScreenSize;
				}
			}
			if (StaticMesh->GetRenderData() && StaticMesh->GetRenderData()->LODResources.IsValidIndex(LODIndex))
			{
				const float RenderScreenSize = StaticMesh->GetRenderData()->ScreenSize[LODIndex].Default;
				if (RenderScreenSize > 0.0f && (!StaticMesh->IsSourceModelValid(LODIndex) || StaticMesh->GetSourceModel(LODIndex).ScreenSize.Default <= 0.0f))
				{
					ScreenSize = RenderScreenSize;
				}
			}
		}
		else if (SkeletalMesh)
		{
			if (const FSkeletalMeshLODInfo* LODInfo = SkeletalMesh->GetLODInfo(LODIndex))
			{
				if (LODInfo->ScreenSize.Default > 0.0f)
				{
					ScreenSize = LODInfo->ScreenSize.Default;
				}
			}
		}
		RawScreenSizes.Add(ScreenSize);
	}

	FluxPrimeVATLODPrivate::SanitizeMonotonicScreenSizes(RawScreenSizes);

	DataAsset->Modify();
	DataAsset->LODSettings.SetNum(TargetCount);
	for (int32 LODIndex = 0; LODIndex < TargetCount; ++LODIndex)
	{
		FFluxPrimeVATLODSettings& Entry = DataAsset->LODSettings[LODIndex];
		Entry.PercentTriangles = 1.0f;
		Entry.ScreenSize = RawScreenSizes[LODIndex];
	}
	DataAsset->MarkPackageDirty();
	return true;
}

FFluxPrimeVATLODResult FFluxPrimeVATLODService::ValidateForMultiLODBake(
	const UFluxPrimeAnimationData* DataAsset,
	const FFluxPrimeVATBakeOptions& Options,
	const bool bRequireEditorWorld)
{
	FFluxPrimeVATLODResult Result;

	if (!DataAsset)
	{
		Result.Errors.Add(TEXT("Animation DataAsset is null."));
		Result.bSucceeded = false;
		return Result;
	}

	// Never silently fall back to single-LOD if StaticMesh or SkeletalMesh has > 1 LOD.
	if (DataAsset->LODSettings.IsEmpty())
	{
		const FFluxPrimeVATLODMeshInspection Inspection = InspectMeshLODCounts(DataAsset);
		if (!Inspection.bHasMultiLODSource)
		{
			const FFluxPrimeVATBakeResult SingleResult = FFluxPrimeVATBakeService::ValidateForBake(
				DataAsset,
				Options,
				bRequireEditorWorld);
			Result.bSucceeded = SingleResult.bSucceeded;
			Result.bUsedSingleLODFallback = true;
			Result.Errors = SingleResult.Errors;
			Result.Warnings = SingleResult.Warnings;
			return Result;
		}

		if (!Options.bAutoPopulateLODSettingsFromMesh)
		{
			Result.Errors.Add(FString::Printf(
				TEXT("LODSettings is empty, but StaticMesh has %d LOD(s) and SkeletalMesh has %d LOD(s). Populate LODSettings (or run Build & Bake VAT LODs with Auto-fill from Mesh LODs) instead of silently baking LOD 0 only."),
				Inspection.StaticMeshLODCount,
				Inspection.SkeletalMeshLODCount));
			Result.bSucceeded = false;
			return Result;
		}

		// Read-only preview validation via transient copy so ValidateForMultiLODBake never mutates DataAsset.
		UFluxPrimeAnimationData* PreviewCopy = DuplicateObject<UFluxPrimeAnimationData>(DataAsset, GetTransientPackage());
		if (!PreviewCopy)
		{
			Result.Errors.Add(TEXT("Failed to create transient preview DataAsset to auto-populate LODSettings."));
			Result.bSucceeded = false;
			return Result;
		}
		TArray<FString> PopulateWarnings;
		FString PopulateError;
		if (!PopulateLODSettingsFromMesh(PreviewCopy, PopulateWarnings, PopulateError))
		{
			Result.Errors.Add(PopulateError);
			Result.bSucceeded = false;
			return Result;
		}
		FFluxPrimeVATBakeOptions PreviewOptions = Options;
		PreviewOptions.bAutoPopulateLODSettingsFromMesh = false;
		FFluxPrimeVATLODResult PreviewResult = ValidateForMultiLODBake(PreviewCopy, PreviewOptions, bRequireEditorWorld);
		PreviewResult.Warnings.Append(PopulateWarnings);
		return PreviewResult;
	}

	// Base single-LOD validation (PIE, editor world, SkeletalMesh, StaticMesh, AnimSequences, Bone textures, LOD 0 MI, lightmap UV conflict).
	const FFluxPrimeVATBakeResult BaseValidation = FFluxPrimeVATBakeService::ValidateForBake(
		DataAsset,
		Options,
		bRequireEditorWorld);
	Result.Errors.Append(BaseValidation.Errors);
	Result.Warnings.Append(BaseValidation.Warnings);

	// Mode & index locks
	if (DataAsset->Mode != EAnimToTextureMode::Bone)
	{
		Result.Errors.Add(TEXT("Multi-LOD VAT baking currently supports Bone mode only. Switch Mode to Bone or use single-LOD Bake VAT."));
	}

	if (DataAsset->SkeletalLODIndex != 0)
	{
		Result.Errors.Add(FString::Printf(
			TEXT("Multi-LOD VAT baking requires SkeletalMesh LODIndex = 0 on '%s' (currently %d)."),
			*DataAsset->GetName(),
			DataAsset->SkeletalLODIndex));
	}

	if (DataAsset->StaticLODIndex != 0)
	{
		Result.Errors.Add(FString::Printf(
			TEXT("Multi-LOD VAT baking requires StaticMesh LODIndex = 0 on the source asset '%s' (currently %d)."),
			*DataAsset->GetName(),
			DataAsset->StaticLODIndex));
	}

	if (DataAsset->UVChannel < 0 || DataAsset->UVChannel > 3)
	{
		Result.Errors.Add(FString::Printf(
			TEXT("Multi-LOD VAT baking requires UVChannel between 0 and 3 (currently %d; UE AnimToTexture switches only support UseUV0..UseUV3)."),
			DataAsset->UVChannel));
	}

	// Validate LODSettings array bounds and monotonicity
	const int32 LODCount = DataAsset->LODSettings.Num();
	if (LODCount > MAX_STATIC_MESH_LODS)
	{
		Result.Errors.Add(FString::Printf(
			TEXT("LODSettings has %d entries; StaticMesh supports at most %d LODs."),
			LODCount,
			MAX_STATIC_MESH_LODS));
	}

	if (LODCount > 0)
	{
		const FFluxPrimeVATLODSettings& LOD0 = DataAsset->LODSettings[0];
		if (!FMath::IsNearlyEqual(LOD0.PercentTriangles, 1.0f, KINDA_SMALL_NUMBER))
		{
			Result.Errors.Add(FString::Printf(
				TEXT("LODSettings[0].PercentTriangles must be 1.0 (LOD 0 geometry is never reduced; got %.3f)."),
				LOD0.PercentTriangles));
		}
		if (LOD0.ScreenSize < 0.0f)
		{
			Result.Errors.Add(FString::Printf(
				TEXT("LODSettings[0].ScreenSize must be >= 0.0 (got %.4f)."),
				LOD0.ScreenSize));
		}

		for (int32 Index = 1; Index < LODCount; ++Index)
		{
			const FFluxPrimeVATLODSettings& Prev = DataAsset->LODSettings[Index - 1];
			const FFluxPrimeVATLODSettings& Curr = DataAsset->LODSettings[Index];

			if (Curr.PercentTriangles <= 0.0f || Curr.PercentTriangles > 1.0f)
			{
				Result.Errors.Add(FString::Printf(
					TEXT("LODSettings[%d].PercentTriangles (%.3f) must be in (0.0, 1.0]."),
					Index,
					Curr.PercentTriangles));
			}
			else if (Curr.PercentTriangles > Prev.PercentTriangles + KINDA_SMALL_NUMBER)
			{
				Result.Errors.Add(FString::Printf(
					TEXT("LODSettings[%d].PercentTriangles (%.3f) cannot exceed LODSettings[%d].PercentTriangles (%.3f)."),
					Index,
					Curr.PercentTriangles,
					Index - 1,
					Prev.PercentTriangles));
			}

			if (Curr.ScreenSize < 0.0f)
			{
				Result.Errors.Add(FString::Printf(
					TEXT("LODSettings[%d].ScreenSize must be >= 0.0 (got %.4f)."),
					Index,
					Curr.ScreenSize));
			}
			else if (Curr.ScreenSize >= Prev.ScreenSize - FluxPrimeVATLODPrivate::MinScreenSizeMonotonicDelta)
			{
				Result.Errors.Add(FString::Printf(
					TEXT("LODSettings[%d].ScreenSize (%.4f) must be strictly less than LODSettings[%d].ScreenSize (%.4f) by at least %.4f."),
					Index,
					Curr.ScreenSize,
					Index - 1,
					Prev.ScreenSize,
					FluxPrimeVATLODPrivate::MinScreenSizeMonotonicDelta));
			}
		}
	}

	// StaticMesh checks: writable /Game/ package, valid LOD 0 MeshDescription, single-material-per-model v1 guard
	UStaticMesh* StaticMesh = FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->StaticMesh);
	bool bNeedsAnyReduction = false;
	if (StaticMesh)
	{
		FString MeshWriteError;
		const FString MeshPackageName = StaticMesh->GetOutermost()->GetName();
		if (!FluxPrimeVATLODPrivate::IsWritableGamePackagePath(MeshPackageName, MeshWriteError))
		{
			Result.Errors.Add(FString::Printf(TEXT("StaticMesh '%s': %s"), *StaticMesh->GetName(), *MeshWriteError));
		}

		if (!StaticMesh->IsMeshDescriptionValid(0))
		{
			Result.Errors.Add(FString::Printf(
				TEXT("StaticMesh '%s' has no valid MeshDescription on LOD 0; cannot generate or bake reduced LODs."),
				*StaticMesh->GetName()));
		}
		else
		{
			const int32 LOD0SectionCount = FluxPrimeVATLODPrivate::GetStaticMeshLOD0SectionCount(StaticMesh);
			if (LOD0SectionCount > 1)
			{
				Result.Errors.Add(FString::Printf(
					TEXT("StaticMesh '%s' has %d material sections on LOD 0. The current multi-LOD VAT automation version only supports 1 material per model."),
					*StaticMesh->GetName(),
					LOD0SectionCount));
			}
		}

		for (int32 Index = 1; Index < LODCount; ++Index)
		{
			if (!FluxPrimeVATLODPrivate::ShouldPreserveCustomLODGeometry(StaticMesh, Index, DataAsset->LODSettings[Index]))
			{
				bNeedsAnyReduction = true;
				break;
			}
		}
	}

	// Verify static mesh reduction interface is available when reduction is needed
	if (bNeedsAnyReduction)
	{
		IMeshReduction* MeshReduction = nullptr;
		if (FModuleManager::Get().IsModuleLoaded(TEXT("MeshReductionInterface")) ||
			FModuleManager::Get().LoadModule(TEXT("MeshReductionInterface")) != nullptr)
		{
			IMeshReductionManagerModule& ReductionModule =
				FModuleManager::Get().LoadModuleChecked<IMeshReductionManagerModule>(TEXT("MeshReductionInterface"));
			MeshReduction = ReductionModule.GetStaticMeshReductionInterface();
		}

		if (!MeshReduction || !MeshReduction->IsSupported())
		{
			Result.Errors.Add(TEXT("StaticMesh reduction interface (MeshReductionInterface) is unavailable or unsupported; cannot generate reduced LODs."));
		}
	}

	// Validate StaticLODBaseMaterial when bLastLODDisableWPO is enabled
	const bool bUseNonWPOLastLOD = DataAsset->bLastLODDisableWPO && LODCount >= 2;
	UMaterialInterface* StaticLODParent = nullptr;
	if (bUseNonWPOLastLOD)
	{
		FString StaticParentPath;
		StaticLODParent = FluxPrimeVATLODPrivate::ResolveStaticLODBaseMaterial(DataAsset, StaticParentPath);
		if (!StaticLODParent)
		{
			if (StaticParentPath.IsEmpty())
			{
				Result.Errors.Add(TEXT("bLastLODDisableWPO is enabled, but neither StaticLODBaseMaterial on this DataAsset nor DefaultStaticLODBaseMaterial in Project Settings (Plugins -> FluxPrime Editor -> VAT) is assigned."));
			}
			else
			{
				Result.Errors.Add(FString::Printf(
					TEXT("StaticLODBaseMaterial '%s' could not be loaded."),
					*StaticParentPath));
			}
		}
		else if (!DataAsset->TargetMaterialInstances.IsEmpty())
		{
			if (UMaterialInstanceConstant* LOD0MI = FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->TargetMaterialInstances[0]))
			{
				if (LOD0MI->GetBaseMaterial() && StaticLODParent->GetBaseMaterial() == LOD0MI->GetBaseMaterial())
				{
					Result.Warnings.Add(FString::Printf(
						TEXT("StaticLODBaseMaterial '%s' shares the same base material as LOD 0 ('%s'); ensure it does not evaluate World Position Offset."),
						*StaticLODParent->GetName(),
						*LOD0MI->GetBaseMaterial()->GetName()));
				}
			}
		}
	}

	// Validate per-LOD asset bindings & VAT/LOD<n>/ provisioning destinations
	const FString BaseName = FluxPrimeVATLODPrivate::DeriveEntityBaseName(DataAsset);
	const FString VATRootFolder = FluxPrimeVATLODPrivate::ResolveVATRootFolder(DataAsset);

	for (int32 Index = 1; Index < LODCount; ++Index)
	{
		const FFluxPrimeVATLODSettings& Entry = DataAsset->LODSettings[Index];
		const bool bIsNonWPO = bUseNonWPOLastLOD && (Index == LODCount - 1);
		const FString LODFolder = VATRootFolder / FString::Printf(TEXT("LOD%d"), Index);

		if (!bIsNonWPO)
		{
			if (!Entry.BoneWeightTexture.IsNull())
			{
				if (!FluxPrimeVATLODPrivate::TryLoadSoftAsset(Entry.BoneWeightTexture))
				{
					Result.Errors.Add(FString::Printf(
						TEXT("LODSettings[%d].BoneWeightTexture ('%s') could not be loaded."),
						Index,
						*Entry.BoneWeightTexture.ToString()));
				}
			}
			else
			{
				const FString TexName = FString::Printf(TEXT("TX_%s_BoneWeight_LOD%d"), *BaseName, Index);
				FString PathError;
				if (!FluxPrimeVATLODPrivate::ValidateOrInspectProvisionPath(
					LODFolder,
					TexName,
					UTexture2D::StaticClass(),
					PathError))
				{
					Result.Errors.Add(FString::Printf(TEXT("LOD %d BoneWeight texture: %s"), Index, *PathError));
				}
			}
		}

		if (!Entry.MaterialInstance.IsNull())
		{
			UMaterialInstanceConstant* ExistingMI = FluxPrimeVATLODPrivate::TryLoadSoftAsset(Entry.MaterialInstance);
			if (!ExistingMI)
			{
				Result.Errors.Add(FString::Printf(
					TEXT("LODSettings[%d].MaterialInstance ('%s') could not be loaded."),
					Index,
					*Entry.MaterialInstance.ToString()));
			}
			else if (!ExistingMI->Parent || !ExistingMI->GetBaseMaterial())
			{
				Result.Errors.Add(FString::Printf(
					TEXT("LODSettings[%d].MaterialInstance ('%s') has no valid parent material."),
					Index,
					*ExistingMI->GetName()));
			}
		}
		else
		{
			const FString MIName = bIsNonWPO
				? FString::Printf(TEXT("MI_%s_VAT_LOD%d_NoWPO"), *BaseName, Index)
				: FString::Printf(TEXT("MI_%s_VAT_LOD%d"), *BaseName, Index);
			FString PathError;
			if (!FluxPrimeVATLODPrivate::ValidateOrInspectProvisionPath(
				LODFolder,
				MIName,
				UMaterialInstanceConstant::StaticClass(),
				PathError))
			{
				Result.Errors.Add(FString::Printf(TEXT("LOD %d Material Instance: %s"), Index, *PathError));
			}
		}
	}

	Result.bSucceeded = Result.Errors.IsEmpty();
	return Result;
}

bool FFluxPrimeVATLODService::ReduceStaticMeshLODFromBase(
	const FMeshDescription& BaseMeshDescription,
	const FOverlappingCorners& BaseOverlappingCorners,
	const FMeshReductionSettings& ReductionSettings,
	const int32 MinUVChannels,
	FMeshDescription& OutReducedMeshDescription,
	float& OutMaxDeviation,
	FString& OutError)
{
	OutError.Reset();
	OutMaxDeviation = 0.0f;

	if (BaseMeshDescription.IsEmpty() || BaseMeshDescription.Triangles().Num() <= 0)
	{
		OutError = TEXT("Base MeshDescription is empty.");
		return false;
	}

	IMeshReductionManagerModule& ReductionModule =
		FModuleManager::Get().LoadModuleChecked<IMeshReductionManagerModule>(TEXT("MeshReductionInterface"));
	IMeshReduction* MeshReduction = ReductionModule.GetStaticMeshReductionInterface();
	if (!MeshReduction || !MeshReduction->IsSupported())
	{
		OutError = TEXT("StaticMesh reduction interface is unavailable or unsupported.");
		return false;
	}

	OutReducedMeshDescription.Empty();
	FStaticMeshAttributes(OutReducedMeshDescription).Register();

	OutMaxDeviation = ReductionSettings.MaxDeviation;
	MeshReduction->ReduceMeshDescription(
		OutReducedMeshDescription,
		OutMaxDeviation,
		BaseMeshDescription,
		BaseOverlappingCorners,
		ReductionSettings);

	if (OutReducedMeshDescription.IsEmpty() || OutReducedMeshDescription.Triangles().Num() <= 0)
	{
		OutError = FString::Printf(
			TEXT("Mesh reduction produced 0 triangles (PercentTriangles=%.3f)."),
			ReductionSettings.PercentTriangles);
		return false;
	}

	if (OutReducedMeshDescription.NeedsCompact())
	{
		FElementIDRemappings Remappings;
		OutReducedMeshDescription.Compact(Remappings);
	}

	if (MinUVChannels > 0)
	{
		FStaticMeshAttributes ReducedAttributes(OutReducedMeshDescription);
		TVertexInstanceAttributesRef<FVector2f> UVs = ReducedAttributes.GetVertexInstanceUVs();
		const int32 ClampedMinUVs = FMath::Min<int32>(MinUVChannels, MAX_STATIC_TEXCOORDS);
		if (UVs.IsValid() && UVs.GetNumChannels() < ClampedMinUVs)
		{
			UVs.SetNumChannels(ClampedMinUVs);
		}
	}

	return true;
}

bool FFluxPrimeVATLODService::EnsureStaticMeshMaterialSlotsAndBindSections(
	UStaticMesh* StaticMesh,
	const TConstArrayView<FName> SlotNames,
	const TConstArrayView<UMaterialInterface*> SlotMaterials,
	const int32 LODCount,
	FString& OutError)
{
	OutError.Reset();
	if (!StaticMesh)
	{
		OutError = TEXT("StaticMesh is null.");
		return false;
	}

	if (LODCount <= 0 || SlotNames.Num() < LODCount || SlotMaterials.Num() < LODCount)
	{
		OutError = FString::Printf(
			TEXT("Invalid slot inputs for LODCount %d (SlotNames=%d, SlotMaterials=%d)."),
			LODCount,
			SlotNames.Num(),
			SlotMaterials.Num());
		return false;
	}

	TArray<FStaticMaterial> StaticMaterials = StaticMesh->GetStaticMaterials();
	FMeshSectionInfoMap& SectionInfoMap = StaticMesh->GetSectionInfoMap();

	TArray<int32> ClaimedSlotIndices;
	ClaimedSlotIndices.Reserve(LODCount);

	for (int32 LODIndex = 0; LODIndex < LODCount; ++LODIndex)
	{
		const FName DesiredSlotName = SlotNames[LODIndex];
		UMaterialInterface* DesiredMaterial = SlotMaterials[LODIndex];
		int32 TargetSlotIndex = INDEX_NONE;

		if (LODIndex == 0)
		{
			// Preserve existing LOD 0 slot index & slot name when valid to avoid breaking external references.
			int32 ExistingLOD0Index = INDEX_NONE;
			if (SectionInfoMap.IsValidSection(0, 0))
			{
				ExistingLOD0Index = SectionInfoMap.Get(0, 0).MaterialIndex;
			}
			else if (!StaticMaterials.IsEmpty())
			{
				ExistingLOD0Index = 0;
			}

			if (StaticMaterials.IsValidIndex(ExistingLOD0Index))
			{
				TargetSlotIndex = ExistingLOD0Index;
				StaticMaterials[TargetSlotIndex].MaterialInterface = DesiredMaterial;
			}
		}
		else
		{
			// Match by deterministic MaterialSlotName first for idempotent re-bakes.
			for (int32 SlotIdx = 0; SlotIdx < StaticMaterials.Num(); ++SlotIdx)
			{
				if (!ClaimedSlotIndices.Contains(SlotIdx) && StaticMaterials[SlotIdx].MaterialSlotName == DesiredSlotName)
				{
					TargetSlotIndex = SlotIdx;
					StaticMaterials[TargetSlotIndex].MaterialInterface = DesiredMaterial;
					break;
				}
			}

			// Secondary reuse match by existing MaterialInterface pointer (survives manual slot renames).
			if (TargetSlotIndex == INDEX_NONE && DesiredMaterial)
			{
				for (int32 SlotIdx = 0; SlotIdx < StaticMaterials.Num(); ++SlotIdx)
				{
					if (!ClaimedSlotIndices.Contains(SlotIdx) && StaticMaterials[SlotIdx].MaterialInterface == DesiredMaterial)
					{
						TargetSlotIndex = SlotIdx;
						break;
					}
				}
			}
		}

		if (TargetSlotIndex == INDEX_NONE)
		{
			TargetSlotIndex = StaticMaterials.Add(FStaticMaterial(DesiredMaterial, DesiredSlotName, DesiredSlotName));
		}

		ClaimedSlotIndices.Add(TargetSlotIndex);

		// Bind every section present on this LOD while preserving existing per-section rendering flags.
		int32 NumSections = StaticMesh->GetNumSections(LODIndex);
		if (StaticMesh->IsMeshDescriptionValid(LODIndex))
		{
			if (const FMeshDescription* MD = StaticMesh->GetMeshDescription(LODIndex))
			{
				NumSections = FMath::Max(NumSections, MD->PolygonGroups().Num());
			}
		}
		NumSections = FMath::Max(NumSections, 1);

		const FMeshSectionInfo FallbackInfo = SectionInfoMap.IsValidSection(0, 0)
			? SectionInfoMap.Get(0, 0)
			: FMeshSectionInfo();

		for (int32 SectionIndex = 0; SectionIndex < NumSections; ++SectionIndex)
		{
			FMeshSectionInfo SectionInfo = SectionInfoMap.IsValidSection(LODIndex, SectionIndex)
				? SectionInfoMap.Get(LODIndex, SectionIndex)
				: FallbackInfo;
			SectionInfo.MaterialIndex = TargetSlotIndex;
			SectionInfoMap.Set(LODIndex, SectionIndex, SectionInfo);
		}
	}

	// Clean up stale SectionInfoMap entries for removed LODs above LODCount - 1.
	for (int32 StaleLOD = LODCount; StaleLOD < MAX_STATIC_MESH_LODS; ++StaleLOD)
	{
		const int32 StaleSections = SectionInfoMap.GetSectionNumber(StaleLOD);
		for (int32 SectionIndex = 0; SectionIndex < StaleSections; ++SectionIndex)
		{
			SectionInfoMap.Remove(StaleLOD, SectionIndex);
		}
	}

	StaticMesh->SetStaticMaterials(StaticMaterials);
	return true;
}

int32 FFluxPrimeVATLODService::CopyGlobalMaterialParameters(
	const UMaterialInstanceConstant* SourceMI,
	UMaterialInstanceConstant* DestMI)
{
	if (!SourceMI || !DestMI || !DestMI->Parent || !DestMI->GetBaseMaterial())
	{
		return 0;
	}

	int32 CopiedCount = 0;
	DestMI->Modify();

	// Textures
	{
		TArray<FMaterialParameterInfo> DestInfos;
		TArray<FGuid> DestGuids;
		DestMI->GetAllTextureParameterInfo(DestInfos, DestGuids);
		for (const FMaterialParameterInfo& Info : DestInfos)
		{
			if (Info.Association != EMaterialParameterAssociation::GlobalParameter ||
				FluxPrimeVATLODPrivate::IsAnimToTextureParameterName(Info.Name))
			{
				continue;
			}
			UTexture* Value = nullptr;
			if (SourceMI->GetTextureParameterValue(FHashedMaterialParameterInfo(Info), Value, /*bOveriddenOnly=*/true))
			{
				DestMI->SetTextureParameterValueEditorOnly(Info, Value);
				++CopiedCount;
			}
		}
	}

	// Scalars
	{
		TArray<FMaterialParameterInfo> DestInfos;
		TArray<FGuid> DestGuids;
		DestMI->GetAllScalarParameterInfo(DestInfos, DestGuids);
		for (const FMaterialParameterInfo& Info : DestInfos)
		{
			if (Info.Association != EMaterialParameterAssociation::GlobalParameter ||
				FluxPrimeVATLODPrivate::IsAnimToTextureParameterName(Info.Name))
			{
				continue;
			}
			float Value = 0.0f;
			if (SourceMI->GetScalarParameterValue(FHashedMaterialParameterInfo(Info), Value, /*bOveriddenOnly=*/true))
			{
				DestMI->SetScalarParameterValueEditorOnly(Info, Value);
				++CopiedCount;
			}
		}
	}

	// Vectors
	{
		TArray<FMaterialParameterInfo> DestInfos;
		TArray<FGuid> DestGuids;
		DestMI->GetAllVectorParameterInfo(DestInfos, DestGuids);
		for (const FMaterialParameterInfo& Info : DestInfos)
		{
			if (Info.Association != EMaterialParameterAssociation::GlobalParameter ||
				FluxPrimeVATLODPrivate::IsAnimToTextureParameterName(Info.Name))
			{
				continue;
			}
			FLinearColor Value = FLinearColor::Black;
			if (SourceMI->GetVectorParameterValue(FHashedMaterialParameterInfo(Info), Value, /*bOveriddenOnly=*/true))
			{
				DestMI->SetVectorParameterValueEditorOnly(Info, Value);
				++CopiedCount;
			}
		}
	}

	if (CopiedCount > 0)
	{
		DestMI->PostEditChange();
		DestMI->MarkPackageDirty();
	}

	return CopiedCount;
}

FFluxPrimeVATLODProvisionResult FFluxPrimeVATLODService::ProvisionVATLODAssets(
	const FFluxPrimeVATLODProvisionRequest& Request,
	TArray<UObject*>& InOutCreatedAssets)
{
	FFluxPrimeVATLODProvisionResult Result;
	UFluxPrimeAnimationData* DataAsset = Request.DataAsset;
	if (!DataAsset)
	{
		Result.Error = TEXT("Animation DataAsset is null.");
		return Result;
	}

	UTexture2D* LOD0WeightTex = FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->BoneWeightTexture);
	UMaterialInstanceConstant* LOD0MI = !DataAsset->TargetMaterialInstances.IsEmpty()
		? FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->TargetMaterialInstances[0])
		: nullptr;
	if (!LOD0WeightTex || !LOD0MI)
	{
		Result.Error = TEXT("DataAsset must have valid LOD 0 BoneWeightTexture and TargetMaterialInstances[0] before provisioning per-LOD VAT assets.");
		return Result;
	}

	const int32 LODCount = FMath::Max(1, DataAsset->LODSettings.Num());
	if (LODCount > MAX_STATIC_MESH_LODS)
	{
		Result.Error = FString::Printf(
			TEXT("LODSettings has %d entries; StaticMesh supports at most %d LODs."),
			LODCount,
			MAX_STATIC_MESH_LODS);
		return Result;
	}

	const bool bUseNonWPOLastLOD = DataAsset->bLastLODDisableWPO && LODCount >= 2;
	UMaterialInterface* AnimatedLODParent = Request.AnimatedLODBaseMaterialOverride
		? Request.AnimatedLODBaseMaterialOverride
		: LOD0MI->Parent.Get();

	FString StaticParentPath;
	UMaterialInterface* StaticLODParent = Request.StaticLODBaseMaterialOverride
		? Request.StaticLODBaseMaterialOverride
		: (bUseNonWPOLastLOD ? FluxPrimeVATLODPrivate::ResolveStaticLODBaseMaterial(DataAsset, StaticParentPath) : nullptr);

	if (bUseNonWPOLastLOD && !StaticLODParent)
	{
		if (StaticParentPath.IsEmpty())
		{
			Result.Error = TEXT("bLastLODDisableWPO is enabled, but neither StaticLODBaseMaterial on this DataAsset nor DefaultStaticLODBaseMaterial in Project Settings (Plugins -> FluxPrime Editor -> VAT) is assigned.");
		}
		else
		{
			Result.Error = FString::Printf(TEXT("StaticLODBaseMaterial '%s' could not be loaded."), *StaticParentPath);
		}
		return Result;
	}

	const FName AlbedoParamName = FluxPrimeVATLODPrivate::ResolveDefaultAlbedoParameterName();
	if (Request.DefaultAlbedoTexture)
	{
		if (!FluxPrimeVATLODPrivate::TryApplyGlobalTextureParameter(LOD0MI, AlbedoParamName, Request.DefaultAlbedoTexture))
		{
			Result.Warnings.Add(FString::Printf(
				TEXT("Could not apply DefaultAlbedoTexture '%s' to LOD 0 Material Instance '%s' (parameter '%s' not found as a GlobalParameter or MI is unparented)."),
				*Request.DefaultAlbedoTexture->GetName(),
				*LOD0MI->GetName(),
				*AlbedoParamName.ToString()));
		}
	}

	if (Request.StaticMesh && !LOD0MI->PreviewMesh.IsValid())
	{
		LOD0MI->Modify();
		LOD0MI->PreviewMesh = Request.StaticMesh;
		LOD0MI->MarkPackageDirty();
	}

	const FString BaseName = FluxPrimeVATLODPrivate::DeriveEntityBaseName(DataAsset);
	const FString VATRootFolder = FluxPrimeVATLODPrivate::ResolveVATRootFolder(DataAsset);

	Result.ResolvedWeightTextures.SetNumZeroed(LODCount);
	Result.ResolvedMaterialInstances.SetNumZeroed(LODCount);
	Result.SlotNames.SetNum(LODCount);
	Result.SlotMaterials.SetNumZeroed(LODCount);

	// LOD 0 reuses DataAsset->BoneWeightTexture and TargetMaterialInstances[0] verbatim (backward compatible).
	Result.ResolvedWeightTextures[0] = LOD0WeightTex;
	Result.ResolvedMaterialInstances[0] = LOD0MI;
	Result.SlotNames[0] = FName(TEXT("VAT_LOD0"));
	Result.SlotMaterials[0] = LOD0MI;

	DataAsset->Modify();
	for (int32 LODIndex = 1; LODIndex < LODCount; ++LODIndex)
	{
		FFluxPrimeVATLODSettings& Entry = DataAsset->LODSettings[LODIndex];
		const bool bIsNonWPO = bUseNonWPOLastLOD && (LODIndex == LODCount - 1);
		const FString LODFolder = VATRootFolder / FString::Printf(TEXT("LOD%d"), LODIndex);

		// BoneWeightTexture (skip for non-WPO final LOD)
		if (!bIsNonWPO)
		{
			UTexture2D* WeightTex = FluxPrimeVATLODPrivate::TryLoadSoftAsset(Entry.BoneWeightTexture);
			if (!WeightTex)
			{
				const FString TexName = FString::Printf(TEXT("TX_%s_BoneWeight_LOD%d"), *BaseName, LODIndex);
				const FString TexPackage = LODFolder / TexName;
				WeightTex = Cast<UTexture2D>(FluxPrimeVATLODPrivate::TryLoadExistingAssetAtPackage(TexPackage, TexName));
				if (!WeightTex)
				{
					WeightTex = FFluxPrimeAuthoringService::CreatePlaceholderVATTexture(LODFolder, TexName, InOutCreatedAssets);
				}
			}

			if (!WeightTex)
			{
				Result.Error = FString::Printf(TEXT("Failed to provision BoneWeight texture for LOD %d."), LODIndex);
				return Result;
			}

			Entry.BoneWeightTexture = WeightTex;
			Result.ResolvedWeightTextures[LODIndex] = WeightTex;
		}
		else
		{
			Entry.BoneWeightTexture.Reset();
		}

		// MaterialInstance
		UMaterialInstanceConstant* LODMI = FluxPrimeVATLODPrivate::TryLoadSoftAsset(Entry.MaterialInstance);
		bool bNewlyCreatedMI = false;
		if (!LODMI)
		{
			const FString MIName = bIsNonWPO
				? FString::Printf(TEXT("MI_%s_VAT_LOD%d_NoWPO"), *BaseName, LODIndex)
				: FString::Printf(TEXT("MI_%s_VAT_LOD%d"), *BaseName, LODIndex);
			const FString MIPackage = LODFolder / MIName;
			LODMI = Cast<UMaterialInstanceConstant>(FluxPrimeVATLODPrivate::TryLoadExistingAssetAtPackage(MIPackage, MIName));
			if (!LODMI)
			{
				UMaterialInterface* ParentMat = bIsNonWPO ? StaticLODParent : AnimatedLODParent;
				LODMI = FFluxPrimeAuthoringService::CreateVATMaterialInstance(LODFolder, MIName, ParentMat, InOutCreatedAssets);
				bNewlyCreatedMI = (LODMI != nullptr);
			}
		}

		if (!LODMI)
		{
			Result.Error = FString::Printf(TEXT("Failed to provision Material Instance for LOD %d."), LODIndex);
			return Result;
		}

		if (bNewlyCreatedMI)
		{
			// Auto-copy matching non-VAT global parameters (e.g. albedo atlas) from LOD 0 MI on first creation only.
			CopyGlobalMaterialParameters(LOD0MI, LODMI);
			// If LOD 0 MI was unparented or lacked the albedo param while the derived MI exposes it, apply directly.
			if (Request.DefaultAlbedoTexture)
			{
				UTexture* ExistingOverride = nullptr;
				const FHashedMaterialParameterInfo AlbedoInfo(
					AlbedoParamName, EMaterialParameterAssociation::GlobalParameter, INDEX_NONE);
				if (!LODMI->GetTextureParameterValue(AlbedoInfo, ExistingOverride, /*bOveriddenOnly=*/true))
				{
					FluxPrimeVATLODPrivate::TryApplyGlobalTextureParameter(LODMI, AlbedoParamName, Request.DefaultAlbedoTexture);
				}
			}
			if (Request.StaticMesh)
			{
				LODMI->PreviewMesh = Request.StaticMesh;
			}
			LODMI->MarkPackageDirty();
		}

		Entry.MaterialInstance = LODMI;
		Result.ResolvedMaterialInstances[LODIndex] = LODMI;
		Result.SlotNames[LODIndex] = bIsNonWPO
			? FName(*FString::Printf(TEXT("VAT_LOD%d_NoWPO"), LODIndex))
			: FName(*FString::Printf(TEXT("VAT_LOD%d"), LODIndex));
		Result.SlotMaterials[LODIndex] = LODMI;
	}

	if (Request.bBindStaticMeshSlots && Request.StaticMesh)
	{
		FString SlotError;
		Request.StaticMesh->Modify();
		if (!EnsureStaticMeshMaterialSlotsAndBindSections(
			Request.StaticMesh,
			Result.SlotNames,
			Result.SlotMaterials,
			LODCount,
			SlotError))
		{
			Result.Error = FString::Printf(TEXT("Failed to wire StaticMesh material slots: %s"), *SlotError);
			return Result;
		}
		Request.StaticMesh->PostEditChange();
		Request.StaticMesh->MarkPackageDirty();
	}

	DataAsset->MarkPackageDirty();
	Result.bSucceeded = true;
	return Result;
}

bool FFluxPrimeVATLODService::ValidateSkeletalMeshForMirroring(
	const USkeletalMesh* SkeletalMesh,
	const int32 MaxLODs,
	int32& OutMirroredLODCount,
	TArray<FString>& OutWarnings,
	FString& OutError)
{
	OutMirroredLODCount = 0;
	OutError.Reset();

	if (!SkeletalMesh)
	{
		OutError = TEXT("SkeletalMesh is null.");
		return false;
	}

	const int32 RawLODCount = SkeletalMesh->GetLODNum();
	if (RawLODCount <= 0)
	{
		OutError = FString::Printf(TEXT("SkeletalMesh '%s' has no valid LODs."), *SkeletalMesh->GetName());
		return false;
	}

	const int32 ClampedMax = FMath::Clamp(MaxLODs, 1, MAX_STATIC_MESH_LODS);
	const int32 TargetLODCount = FMath::Clamp(RawLODCount, 1, ClampedMax);
	if (RawLODCount > MAX_STATIC_MESH_LODS && MaxLODs >= MAX_STATIC_MESH_LODS)
	{
		OutWarnings.Add(FString::Printf(
			TEXT("SkeletalMesh '%s' has %d LODs; clamping mirrored StaticMesh to MAX_STATIC_MESH_LODS (%d)."),
			*SkeletalMesh->GetName(),
			RawLODCount,
			MAX_STATIC_MESH_LODS));
	}

	for (int32 LODIndex = 0; LODIndex < TargetLODCount; ++LODIndex)
	{
		const int32 SectionCount = FluxPrimeVATLODPrivate::GetSkeletalMeshLODSectionCount(SkeletalMesh, LODIndex);
		if (SectionCount > 1)
		{
			OutError = FString::Printf(
				TEXT("SkeletalMesh '%s' LOD %d has %d material sections. The current multi-LOD VAT automation version only supports 1 material per model."),
				*SkeletalMesh->GetName(),
				LODIndex,
				SectionCount);
			return false;
		}
	}

	OutMirroredLODCount = TargetLODCount;
	return true;
}

bool FFluxPrimeVATLODService::ExtractSkeletalMeshLODScreenSizes(
	const USkeletalMesh* SkeletalMesh,
	const int32 LODCount,
	TArray<float>& OutScreenSizes)
{
	OutScreenSizes.Reset();
	if (!SkeletalMesh || LODCount <= 0)
	{
		return false;
	}

	const int32 ClampedCount = FMath::Clamp(LODCount, 1, MAX_STATIC_MESH_LODS);
	OutScreenSizes.Reserve(ClampedCount);
	for (int32 LODIndex = 0; LODIndex < ClampedCount; ++LODIndex)
	{
		float ScreenSize = (LODIndex == 0) ? 1.0f : (1.0f / static_cast<float>(1 << FMath::Min(LODIndex, 10)));
		if (const FSkeletalMeshLODInfo* LODInfo = SkeletalMesh->GetLODInfo(LODIndex))
		{
			if (LODInfo->ScreenSize.Default > 0.0f)
			{
				ScreenSize = LODInfo->ScreenSize.Default;
			}
		}
		OutScreenSizes.Add(ScreenSize);
	}

	FluxPrimeVATLODPrivate::SanitizeMonotonicScreenSizes(OutScreenSizes);
	return true;
}

UStaticMesh* FFluxPrimeVATLODService::MirrorSkeletalMeshToStaticMesh(
	USkeletalMesh* SkeletalMesh,
	const FString& PackagePath,
	const FString& MeshAssetName,
	const bool bMirrorAllLODs,
	const int32 UVChannel,
	const bool bLastLODDisableWPO,
	const bool bGenerateLOD0LightmapUVs,
	const int32 LightmapUVIndex,
	TArray<UObject*>& InOutCreatedAssets,
	TArray<float>& OutScreenSizes,
	TArray<FString>& OutWarnings,
	FString& OutError)
{
	OutScreenSizes.Reset();
	OutError.Reset();

	const int32 RequestedMaxLODs = bMirrorAllLODs ? MAX_STATIC_MESH_LODS : 1;
	int32 MirroredLODCount = 0;
	if (!ValidateSkeletalMeshForMirroring(SkeletalMesh, RequestedMaxLODs, MirroredLODCount, OutWarnings, OutError))
	{
		return nullptr;
	}

	if (UVChannel < 0 || UVChannel > 3)
	{
		OutError = FString::Printf(TEXT("UVChannel (%d) must be in [0..3]."), UVChannel);
		return nullptr;
	}

	const FString DestinationPackage = PackagePath / MeshAssetName;
	if (!FFluxPrimeAuthoringService::ValidateDestinationPackages({ DestinationPackage }, OutError))
	{
		return nullptr;
	}

	if (!GEditor || GEditor->PlayWorld || !GEditor->GetEditorWorldContext().World())
	{
		OutError = TEXT("Mirroring a SkeletalMesh to a StaticMesh requires an active editor world outside PIE.");
		return nullptr;
	}

	UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transient;
	AActor* TempActor = EditorWorld->SpawnActor<AActor>(SpawnParams);
	if (!TempActor)
	{
		OutError = TEXT("Failed to spawn temporary actor in the editor world for SkeletalMesh conversion.");
		return nullptr;
	}

	UStaticMesh* TempMesh = nullptr;
	ON_SCOPE_EXIT
	{
		if (TempMesh)
		{
			FAssetRegistryModule::AssetDeleted(TempMesh);
			TempMesh->ClearFlags(RF_Public | RF_Standalone);
			TempMesh->MarkAsGarbage();
		}
		if (IsValid(TempActor))
		{
			TempActor->Destroy();
		}
	};

	USkeletalMeshComponent* MeshComponent = NewObject<USkeletalMeshComponent>(TempActor, NAME_None, RF_Transient);
	MeshComponent->SetSkeletalMesh(SkeletalMesh);
	MeshComponent->RegisterComponent();

	TArray<UMeshComponent*> MeshComponents = { MeshComponent };
	IMeshUtilities& MeshUtilities = FModuleManager::Get().LoadModuleChecked<IMeshUtilities>(TEXT("MeshUtilities"));
	TempMesh = MeshUtilities.ConvertMeshesToStaticMesh(
		MeshComponents,
		FTransform::Identity,
		GetTransientPackage()->GetPathName());
	if (!TempMesh || TempMesh->GetNumSourceModels() <= 0)
	{
		OutError = FString::Printf(
			TEXT("Failed to convert SkeletalMesh '%s' via IMeshUtilities::ConvertMeshesToStaticMesh."),
			*SkeletalMesh->GetName());
		return nullptr;
	}

	const int32 TargetLODCount = FMath::Min(MirroredLODCount, TempMesh->GetNumSourceModels());
	if (TargetLODCount < MirroredLODCount)
	{
		OutWarnings.Add(FString::Printf(
			TEXT("SkeletalMesh '%s' reported %d LODs, but conversion produced %d LOD(s)."),
			*SkeletalMesh->GetName(),
			MirroredLODCount,
			TargetLODCount));
	}

	// Extract, validate (NumSections <= 1), and compact every LOD MeshDescription BEFORE creating the destination package.
	const bool bUseNonWPOLastLOD = bLastLODDisableWPO && TargetLODCount >= 2;
	TArray<FMeshDescription> LODDescriptions;
	LODDescriptions.SetNum(TargetLODCount);

	for (int32 LODIndex = 0; LODIndex < TargetLODCount; ++LODIndex)
	{
		if (!TempMesh->IsMeshDescriptionValid(LODIndex) || !TempMesh->CloneMeshDescription(LODIndex, LODDescriptions[LODIndex]) ||
			LODDescriptions[LODIndex].IsEmpty())
		{
			OutError = FString::Printf(
				TEXT("Converted SkeletalMesh '%s' produced an invalid MeshDescription on LOD %d."),
				*SkeletalMesh->GetName(),
				LODIndex);
			return nullptr;
		}

		const int32 NumPolygonGroups = LODDescriptions[LODIndex].PolygonGroups().Num();
		if (NumPolygonGroups > 1)
		{
			OutError = FString::Printf(
				TEXT("SkeletalMesh '%s' LOD %d converted with %d material sections. The current multi-LOD VAT automation version only supports 1 material per model."),
				*SkeletalMesh->GetName(),
				LODIndex,
				NumPolygonGroups);
			return nullptr;
		}

		if (LODDescriptions[LODIndex].NeedsCompact())
		{
			FElementIDRemappings Remappings;
			LODDescriptions[LODIndex].Compact(Remappings);
		}

		const bool bIsNonWPO = bUseNonWPOLastLOD && (LODIndex == TargetLODCount - 1);
		int32 RequiredUVChannels = bIsNonWPO ? 1 : (UVChannel + 1);
		if (LODIndex == 0 && bGenerateLOD0LightmapUVs)
		{
			RequiredUVChannels = FMath::Max(RequiredUVChannels, LightmapUVIndex + 1);
		}
		RequiredUVChannels = FMath::Min<int32>(RequiredUVChannels, MAX_STATIC_TEXCOORDS);

		FStaticMeshAttributes Attrs(LODDescriptions[LODIndex]);
		TVertexInstanceAttributesRef<FVector2f> UVs = Attrs.GetVertexInstanceUVs();
		if (UVs.IsValid() && UVs.GetNumChannels() < RequiredUVChannels)
		{
			UVs.SetNumChannels(RequiredUVChannels);
		}
	}

	ExtractSkeletalMeshLODScreenSizes(SkeletalMesh, TargetLODCount, OutScreenSizes);

	// Now create the destination UPackage and UStaticMesh (only after all pre-checks & extractions succeeded).
	UPackage* DestPackage = CreatePackage(*DestinationPackage);
	if (!DestPackage)
	{
		OutError = FString::Printf(TEXT("Failed to create package '%s'."), *DestinationPackage);
		return nullptr;
	}

	UStaticMesh* OutMesh = NewObject<UStaticMesh>(DestPackage, *MeshAssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!OutMesh)
	{
		OutError = FString::Printf(TEXT("Failed to create UStaticMesh '%s'."), *DestinationPackage);
		return nullptr;
	}

	OutMesh->InitResources();
	OutMesh->SetLightingGuid();
	OutMesh->ImportVersion = EImportStaticMeshVersion::LastVersion;
	OutMesh->SetNumSourceModels(TargetLODCount);
	OutMesh->bAutoComputeLODScreenSize = 0;

	const FMeshSectionInfoMap& TempSections = TempMesh->GetSectionInfoMap();
	for (int32 LODIndex = 0; LODIndex < TargetLODCount; ++LODIndex)
	{
		const bool bIsNonWPO = bUseNonWPOLastLOD && (LODIndex == TargetLODCount - 1);
		FStaticMeshSourceModel& SrcModel = OutMesh->GetSourceModel(LODIndex);
		SrcModel.BuildSettings.bRecomputeNormals = false;
		SrcModel.BuildSettings.bRecomputeTangents = false;
		SrcModel.BuildSettings.bRemoveDegenerates = true;
		SrcModel.BuildSettings.bUseHighPrecisionTangentBasis = false;
		SrcModel.BuildSettings.bUseFullPrecisionUVs = !bIsNonWPO;
		SrcModel.BuildSettings.bGenerateLightmapUVs = (LODIndex == 0) ? bGenerateLOD0LightmapUVs : false;
		SrcModel.BuildSettings.SrcLightmapIndex = 0;
		SrcModel.BuildSettings.DstLightmapIndex = (LODIndex == 0 && bGenerateLOD0LightmapUVs) ? LightmapUVIndex : 0;

		// Lock reduction off so subsequent StaticMesh->Build() calls never regenerate LOD n or wipe baked UV1.
		SrcModel.ReductionSettings.PercentTriangles = 1.0f;
		SrcModel.ReductionSettings.PercentVertices = 1.0f;
		SrcModel.ReductionSettings.MaxDeviation = 0.0f;
		SrcModel.ReductionSettings.BaseLODModel = LODIndex;
		SrcModel.ScreenSize = OutScreenSizes[LODIndex];

		OutMesh->CreateMeshDescription(LODIndex, MoveTemp(LODDescriptions[LODIndex]));
		OutMesh->CommitMeshDescription(LODIndex);

		FMeshSectionInfo SectionInfo = TempSections.IsValidSection(LODIndex, 0)
			? TempSections.Get(LODIndex, 0)
			: FMeshSectionInfo(0);
		SectionInfo.MaterialIndex = 0;
		OutMesh->GetSectionInfoMap().Set(LODIndex, 0, SectionInfo);
	}
	OutMesh->GetOriginalSectionInfoMap().CopyFrom(OutMesh->GetSectionInfoMap());

	UMaterialInterface* InitialSlotMat = !TempMesh->GetStaticMaterials().IsEmpty()
		? TempMesh->GetStaticMaterials()[0].MaterialInterface.Get()
		: nullptr;
	OutMesh->SetStaticMaterials({ FStaticMaterial(InitialSlotMat, FName(TEXT("VAT_LOD0")), FName(TEXT("VAT_LOD0"))) });

	if (bGenerateLOD0LightmapUVs)
	{
		OutMesh->SetLightMapCoordinateIndex(LightmapUVIndex);
	}

	OutMesh->Build(false);
	OutMesh->PostEditChange();
	FAssetRegistryModule::AssetCreated(OutMesh);
	OutMesh->MarkPackageDirty();
	InOutCreatedAssets.Add(OutMesh);
	return OutMesh;
}

FFluxPrimeVATLODResult FFluxPrimeVATLODService::BuildAndBakeLODs(
	UFluxPrimeAnimationData* DataAsset,
	const FFluxPrimeVATBakeOptions& Options)
{
	TArray<FString> PrePopulateWarnings;
	if (DataAsset && DataAsset->LODSettings.IsEmpty() && Options.bAutoPopulateLODSettingsFromMesh)
	{
		const FFluxPrimeVATLODMeshInspection Inspection = InspectMeshLODCounts(DataAsset);
		if (Inspection.bHasMultiLODSource)
		{
			FString PopulateError;
			if (!PopulateLODSettingsFromMesh(DataAsset, PrePopulateWarnings, PopulateError))
			{
				FFluxPrimeVATLODResult FailResult;
				FailResult.bSucceeded = false;
				FailResult.Errors.Add(PopulateError);
				FailResult.Warnings = MoveTemp(PrePopulateWarnings);
				return FailResult;
			}
		}
	}

	FFluxPrimeVATLODResult Result = ValidateForMultiLODBake(DataAsset, Options, /*bRequireEditorWorld=*/true);
	Result.Warnings.Append(PrePopulateWarnings);
	if (!Result.bSucceeded)
	{
		return Result;
	}

	// Single-LOD fallback when LODSettings is empty.
	if (Result.bUsedSingleLODFallback)
	{
		const FFluxPrimeVATBakeResult SingleResult = FFluxPrimeVATBakeService::BakeVAT(DataAsset, Options);
		Result.bSucceeded = SingleResult.bSucceeded;
		Result.UpdatedMaterialCount = SingleResult.UpdatedMaterialCount;
		Result.Errors = SingleResult.Errors;
		Result.Warnings = SingleResult.Warnings;
		Result.DirtyAssets = SingleResult.DirtyAssets;
		if (Result.bSucceeded)
		{
			Result.BuiltLODCount = 1;
			Result.BakedVATLODCount = 1;
		}
		return Result;
	}

	UStaticMesh* StaticMesh = FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->StaticMesh);
	UMaterialInstanceConstant* LOD0MI = FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->TargetMaterialInstances[0]);
	UTexture2D* SharedPosTex = FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->BonePositionTexture);
	UTexture2D* SharedRotTex = FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->BoneRotationTexture);
	UTexture2D* LOD0WeightTex = FluxPrimeVATLODPrivate::TryLoadSoftAsset(DataAsset->BoneWeightTexture);

	const int32 LODCount = DataAsset->LODSettings.Num();
	const bool bUseNonWPOLastLOD = DataAsset->bLastLODDisableWPO && LODCount >= 2;
	FString StaticParentPath;
	UMaterialInterface* StaticLODParent = bUseNonWPOLastLOD
		? FluxPrimeVATLODPrivate::ResolveStaticLODBaseMaterial(DataAsset, StaticParentPath)
		: nullptr;
	UMaterialInterface* AnimatedLODParent = LOD0MI ? LOD0MI->Parent.Get() : nullptr;

	// Step 1: Close open StaticMesh Editor tabs during LOD/MeshDescription edits and reopen on exit.
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	const bool bReopenMeshEditor = AssetEditorSubsystem && AssetEditorSubsystem->FindEditorForAsset(StaticMesh, false) != nullptr;
	if (bReopenMeshEditor)
	{
		AssetEditorSubsystem->CloseAllEditorsForAsset(StaticMesh);
	}
	ON_SCOPE_EXIT
	{
		if (bReopenMeshEditor && AssetEditorSubsystem && IsValid(StaticMesh))
		{
			AssetEditorSubsystem->OpenEditorForAsset(StaticMesh);
		}
	};

	// Step 2: Prepare/reduce all LOD 1..N MeshDescriptions in memory BEFORE creating assets or mutating StaticMesh.
	FMeshDescription BaseLOD0MD;
	if (!StaticMesh->CloneMeshDescription(0, BaseLOD0MD) || BaseLOD0MD.IsEmpty())
	{
		Result.bSucceeded = false;
		Result.Errors.Add(FString::Printf(TEXT("Failed to clone LOD 0 MeshDescription from StaticMesh '%s'."), *StaticMesh->GetName()));
		return Result;
	}

	const FMeshBuildSettings& LOD0BuildSettings = StaticMesh->GetSourceModel(0).BuildSettings;
	const float ComparisonThreshold = LOD0BuildSettings.bRemoveDegenerates ? THRESH_POINTS_ARE_SAME : 0.0f;
	if (BaseLOD0MD.NeedsCompact())
	{
		FElementIDRemappings Remappings;
		BaseLOD0MD.Compact(Remappings);
	}
	FStaticMeshOperations::ValidateAndFixData(BaseLOD0MD, StaticMesh->GetName());
	FStaticMeshOperations::ComputeTriangleTangentsAndNormals(BaseLOD0MD, ComparisonThreshold, *StaticMesh->GetPathName());

	FOverlappingCorners BaseOverlappingCorners;
	FStaticMeshOperations::FindOverlappingCorners(BaseOverlappingCorners, BaseLOD0MD, ComparisonThreshold);

	TArray<FMeshDescription> PreparedLODDescriptions;
	PreparedLODDescriptions.SetNum(LODCount);

	for (int32 LODIndex = 1; LODIndex < LODCount; ++LODIndex)
	{
		const FFluxPrimeVATLODSettings& Entry = DataAsset->LODSettings[LODIndex];
		const bool bIsNonWPO = bUseNonWPOLastLOD && (LODIndex == LODCount - 1);
		const int32 MinUVChannels = bIsNonWPO ? 1 : (DataAsset->UVChannel + 1);

		if (FluxPrimeVATLODPrivate::ShouldPreserveCustomLODGeometry(StaticMesh, LODIndex, Entry))
		{
			if (!StaticMesh->CloneMeshDescription(LODIndex, PreparedLODDescriptions[LODIndex]) ||
				PreparedLODDescriptions[LODIndex].IsEmpty())
			{
				Result.bSucceeded = false;
				Result.Errors.Add(FString::Printf(
					TEXT("Failed to clone custom LOD %d MeshDescription from StaticMesh '%s'."),
					LODIndex,
					*StaticMesh->GetName()));
				return Result;
			}
			if (PreparedLODDescriptions[LODIndex].NeedsCompact())
			{
				FElementIDRemappings Remappings;
				PreparedLODDescriptions[LODIndex].Compact(Remappings);
			}
			FStaticMeshAttributes CustomAttrs(PreparedLODDescriptions[LODIndex]);
			TVertexInstanceAttributesRef<FVector2f> UVs = CustomAttrs.GetVertexInstanceUVs();
			const int32 ClampedMinUVs = FMath::Min<int32>(MinUVChannels, MAX_STATIC_TEXCOORDS);
			if (UVs.IsValid() && UVs.GetNumChannels() < ClampedMinUVs)
			{
				UVs.SetNumChannels(ClampedMinUVs);
			}
		}
		else
		{
			FMeshReductionSettings ReductionSettings = StaticMesh->GetSourceModel(0).ReductionSettings;
			ReductionSettings.PercentTriangles = Entry.PercentTriangles;
			ReductionSettings.PercentVertices = 1.0f;
			ReductionSettings.MaxDeviation = 0.0f;
			ReductionSettings.BaseLODModel = 0;
			ReductionSettings.TerminationCriterion = EStaticMeshReductionTerimationCriterion::Triangles;

			float OutMaxDeviation = 0.0f;
			FString ReduceError;
			if (!ReduceStaticMeshLODFromBase(
				BaseLOD0MD,
				BaseOverlappingCorners,
				ReductionSettings,
				MinUVChannels,
				PreparedLODDescriptions[LODIndex],
				OutMaxDeviation,
				ReduceError))
			{
				Result.bSucceeded = false;
				Result.Errors.Add(FString::Printf(TEXT("LOD %d reduction failed: %s"), LODIndex, *ReduceError));
				return Result;
			}
		}
	}

	// Step 3: Capture full rollback snapshots before creating assets or mutating StaticMesh/DataAsset.
	FluxPrimeVATLODPrivate::FStaticMeshSnapshot MeshSnapshot;
	MeshSnapshot.Capture(StaticMesh);
	FluxPrimeVATLODPrivate::FAnimationDataSnapshot DataAssetSnapshot;
	DataAssetSnapshot.Capture(DataAsset);

	auto RollbackAll = [&](const FString& Reason)
	{
		Result.bSucceeded = false;
		if (!Reason.IsEmpty())
		{
			Result.Errors.Add(Reason);
		}
		FString RollbackError;
		if (!Result.CreatedAssets.IsEmpty())
		{
			FFluxPrimeAuthoringService::RollbackCreatedAssets(
				Result.CreatedAssets,
				Result.RemainingPaths,
				RollbackError,
				TEXT("Rolled back newly created multi-LOD VAT assets."));
			if (!RollbackError.IsEmpty() && !Result.RemainingPaths.IsEmpty())
			{
				Result.Warnings.Add(RollbackError);
			}
		}
		DataAssetSnapshot.Restore(DataAsset);
		MeshSnapshot.Restore(StaticMesh);
	};

	// Step 4: Provision or idempotently reuse per-LOD BoneWeight textures & Material Instances under VAT/LOD<n>/
	// via the shared ProvisionVATLODAssets helper (slots are wired once in Step 7 after baking completes).
	FFluxPrimeVATLODProvisionRequest ProvisionRequest;
	ProvisionRequest.DataAsset = DataAsset;
	ProvisionRequest.StaticMesh = StaticMesh;
	ProvisionRequest.AnimatedLODBaseMaterialOverride = AnimatedLODParent;
	ProvisionRequest.StaticLODBaseMaterialOverride = StaticLODParent;
	ProvisionRequest.bBindStaticMeshSlots = false;

	const FFluxPrimeVATLODProvisionResult ProvisionResult = ProvisionVATLODAssets(ProvisionRequest, Result.CreatedAssets);
	Result.Warnings.Append(ProvisionResult.Warnings);
	if (!ProvisionResult.bSucceeded)
	{
		RollbackAll(ProvisionResult.Error);
		return Result;
	}

	const TArray<UTexture2D*>& ResolvedWeightTextures = ProvisionResult.ResolvedWeightTextures;
	const TArray<UMaterialInstanceConstant*>& ResolvedMIs = ProvisionResult.ResolvedMaterialInstances;
	const TArray<FName>& SlotNames = ProvisionResult.SlotNames;
	const TArray<UMaterialInterface*>& SlotMaterials = ProvisionResult.SlotMaterials;

	// Step 5: Commit StaticMesh LOD chain with materialized MeshDescriptions, disabled lightmap UV gen on LOD 1..N, and manual ScreenSizes.
	StaticMesh->Modify();
	StaticMesh->SetNumSourceModels(LODCount);
	StaticMesh->bAutoComputeLODScreenSize = 0;
	StaticMesh->GetSourceModel(0).ScreenSize = DataAsset->LODSettings[0].ScreenSize;

	for (int32 LODIndex = 1; LODIndex < LODCount; ++LODIndex)
	{
		const bool bIsNonWPO = bUseNonWPOLastLOD && (LODIndex == LODCount - 1);
		FStaticMeshSourceModel& SrcModel = StaticMesh->GetSourceModel(LODIndex);
		SrcModel.BuildSettings = LOD0BuildSettings;
		SrcModel.BuildSettings.bGenerateLightmapUVs = false;
		SrcModel.BuildSettings.bUseFullPrecisionUVs = bIsNonWPO ? LOD0BuildSettings.bUseFullPrecisionUVs : true;

		// Lock reduction off so subsequent StaticMesh->Build() calls never regenerate LOD n and wipe baked VAT UVs.
		SrcModel.ReductionSettings = StaticMesh->GetSourceModel(0).ReductionSettings;
		SrcModel.ReductionSettings.PercentTriangles = 1.0f;
		SrcModel.ReductionSettings.PercentVertices = 1.0f;
		SrcModel.ReductionSettings.MaxDeviation = 0.0f;
		SrcModel.ReductionSettings.BaseLODModel = LODIndex;
		SrcModel.ScreenSize = DataAsset->LODSettings[LODIndex].ScreenSize;

		StaticMesh->CreateMeshDescription(LODIndex, MoveTemp(PreparedLODDescriptions[LODIndex]));
		StaticMesh->CommitMeshDescription(LODIndex);
	}

	StaticMesh->PostEditChange();

	// Step 6: Isolated per-LOD baking via transient UFluxPrimeAnimationData duplicates.
	// LOD 0 runs first with bConfigureLightmapIndex = true; LOD 1..LastAnimated run with bConfigureLightmapIndex = false
	// and real shared BonePosition/BoneRotation textures (idempotent writes, zero transient-pointer leak risk).
	FVector LOD0PositiveBoundsExt = FVector::ZeroVector;
	FVector LOD0NegativeBoundsExt = FVector::ZeroVector;
	int32 BakedVATCount = 0;
	int32 UpdatedMICount = 0;

	for (int32 LODIndex = 0; LODIndex < LODCount; ++LODIndex)
	{
		const bool bIsNonWPO = bUseNonWPOLastLOD && (LODIndex == LODCount - 1);
		if (bIsNonWPO)
		{
			continue;
		}

		const FFluxPrimeVATLODSettings& Entry = DataAsset->LODSettings[LODIndex];
		UFluxPrimeAnimationData* TransientDA = DuplicateObject<UFluxPrimeAnimationData>(DataAsset, GetTransientPackage());
		if (!TransientDA)
		{
			RollbackAll(FString::Printf(TEXT("Failed to allocate transient Animation DataAsset for LOD %d."), LODIndex));
			return Result;
		}

		TransientDA->Mode = EAnimToTextureMode::Bone;
		TransientDA->SkeletalLODIndex = 0;
		TransientDA->StaticLODIndex = LODIndex;
		TransientDA->UVChannel = DataAsset->UVChannel;
		TransientDA->BonePositionTexture = SharedPosTex;
		TransientDA->BoneRotationTexture = SharedRotTex;
		TransientDA->BoneWeightTexture = ResolvedWeightTextures[LODIndex];
		if (Entry.NumDriverTrianglesOverride > 0)
		{
			TransientDA->NumDriverTriangles = Entry.NumDriverTrianglesOverride;
		}
		if (Entry.SigmaOverride > 0.0f)
		{
			TransientDA->Sigma = Entry.SigmaOverride;
		}

		// Single-entry TargetMaterialInstances ensures baking LOD n can never overwrite LOD 0's Material Instance.
		// Clear DataAnimations on the transient copy so clip-range warnings emit once from the source LOD 0 DataAsset.
		TransientDA->DataAnimations.Reset();
		TransientDA->TargetMaterialInstances.Reset();
		TransientDA->TargetMaterialInstances.Add(ResolvedMIs[LODIndex]);

		FFluxPrimeVATBakeOptions LODOptions = Options;
		LODOptions.bConfigureLightmapIndex = (LODIndex == 0);
		LODOptions.bGenerateLightmapUVs = (LODIndex == 0) ? Options.bGenerateLightmapUVs : false;
		LODOptions.TargetMaterialOverrides.Reset();
		LODOptions.TargetMaterialOverrides.Add(ResolvedMIs[LODIndex]);

		const FFluxPrimeVATBakeResult LODBakeResult = FFluxPrimeVATBakeService::BakeVAT(TransientDA, LODOptions);
		if (!LODBakeResult.bSucceeded)
		{
			RollbackAll(FString::Printf(TEXT("LOD %d VAT bake failed: %s"), LODIndex, *FString::Join(LODBakeResult.Errors, TEXT("; "))));
			return Result;
		}

		++BakedVATCount;
		UpdatedMICount += LODBakeResult.UpdatedMaterialCount;
		for (const FString& Warning : LODBakeResult.Warnings)
		{
			Result.Warnings.Add(FString::Printf(TEXT("[LOD %d] %s"), LODIndex, *Warning));
		}

		if (LODIndex == 0)
		{
			// Sync only LOD 0 metadata back onto source DataAsset (never clobbered by LOD 1..N).
			FluxPrimeVATLODPrivate::CopyBakedBoneMetadata(TransientDA, DataAsset);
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

			LOD0PositiveBoundsExt = StaticMesh->GetPositiveBoundsExtension();
			LOD0NegativeBoundsExt = StaticMesh->GetNegativeBoundsExtension();
		}
	}

	// Step 7: Restore bit-exact LOD 0 bounds extensions, enforce manual ScreenSizes, wire Material Slots & SectionInfoMap, and rebuild once.
	StaticMesh->SetPositiveBoundsExtension(LOD0PositiveBoundsExt);
	StaticMesh->SetNegativeBoundsExtension(LOD0NegativeBoundsExt);
	StaticMesh->CalculateExtendedBounds();
	StaticMesh->bAutoComputeLODScreenSize = 0;
	for (int32 LODIndex = 0; LODIndex < LODCount; ++LODIndex)
	{
		StaticMesh->GetSourceModel(LODIndex).ScreenSize = DataAsset->LODSettings[LODIndex].ScreenSize;
	}

	FString SlotError;
	if (!EnsureStaticMeshMaterialSlotsAndBindSections(StaticMesh, SlotNames, SlotMaterials, LODCount, SlotError))
	{
		RollbackAll(FString::Printf(TEXT("Failed to wire StaticMesh material slots: %s"), *SlotError));
		return Result;
	}

	StaticMesh->PostEditChange();

	// Step 8: Mark all modified and created packages dirty (never auto-save).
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
	MarkDirtyAndRecord(SharedPosTex);
	MarkDirtyAndRecord(SharedRotTex);
	for (UTexture2D* WeightTex : ResolvedWeightTextures)
	{
		MarkDirtyAndRecord(WeightTex);
	}
	for (UMaterialInstanceConstant* MI : ResolvedMIs)
	{
		MarkDirtyAndRecord(MI);
	}

	Result.bSucceeded = true;
	Result.BuiltLODCount = LODCount;
	Result.BakedVATLODCount = BakedVATCount;
	Result.UpdatedMaterialCount = UpdatedMICount;
	return Result;
}
