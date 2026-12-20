#include "Authoring/FluxPrimeAuthoringService.h"

#include "AnimToTextureDataAsset.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Authoring/FluxPrimeVATBakeService.h"
#include "Authoring/FluxPrimeVATLODService.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Factories/DataAssetFactory.h"
#include "Factories/MaterialInstanceConstantFactoryNew.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "ScopedTransaction.h"
#include "Settings/FluxPrimeEditorSettings.h"

namespace FluxPrimeAuthoringPrivate
{
	struct FVATBundleTargets
	{
		FString DataAssetFolder;
		FString SharedOutputFolder;
		FString LOD0OutputFolder;
		FString DataAssetName;
		FString BonePositionName;
		FString BoneRotationName;
		FString BoneWeightName;
		FString MaterialInstanceName;

		void AppendPackages(TArray<FString>& OutPackages) const
		{
			OutPackages.Add(DataAssetFolder / DataAssetName);
			OutPackages.Add(SharedOutputFolder / BonePositionName);
			OutPackages.Add(SharedOutputFolder / BoneRotationName);
			OutPackages.Add(LOD0OutputFolder / BoneWeightName);
			OutPackages.Add(LOD0OutputFolder / MaterialInstanceName);
		}
	};

	static FVATBundleTargets BuildVATBundleTargets(const FString& PackagePath, const FString& Name, const bool bUseVATSubfolder)
	{
		FVATBundleTargets Targets;
		Targets.DataAssetFolder = PackagePath;
		Targets.SharedOutputFolder = bUseVATSubfolder ? (PackagePath / TEXT("VAT")) : PackagePath;
		Targets.LOD0OutputFolder = bUseVATSubfolder ? (Targets.SharedOutputFolder / TEXT("LOD0")) : PackagePath;
		Targets.DataAssetName = TEXT("DA_") + Name + TEXT("_VAT");
		Targets.BonePositionName = TEXT("TX_") + Name + TEXT("_BonePosition");
		Targets.BoneRotationName = TEXT("TX_") + Name + TEXT("_BoneRotation");
		Targets.BoneWeightName = TEXT("TX_") + Name + TEXT("_BoneWeight_LOD0");
		Targets.MaterialInstanceName = TEXT("MI_") + Name + TEXT("_VAT_LOD0");
		return Targets;
	}

	static bool ValidateFolderAndName(const FString& PackagePath, const FString& Name, const TCHAR* FolderError, FString& OutError)
	{
		if (!PackagePath.StartsWith(TEXT("/Game/")) ||
			!FPackageName::IsValidLongPackageName(PackagePath))
		{
			OutError = FolderError;
			return false;
		}
		if ((GEditor && GEditor->PlayWorld) || Name.IsEmpty() ||
			!Name.ToLower().Equals(FPaths::MakeValidFileName(Name).ToLower()) ||
			Name.Contains(TEXT("/")) || Name.Contains(TEXT(".")))
		{
			OutError = TEXT("Stop PIE and use a nonempty asset name without path separators or punctuation.");
			return false;
		}
		return true;
	}

	static bool ResolveVATBaseMaterial(
		const TSoftObjectPtr<UMaterialInterface>& OverrideMaterial,
		const FString& MaterialInstanceName,
		UMaterialInterface*& OutBaseMaterial,
		FFluxPrimeAuthoringResult& Result)
	{
		OutBaseMaterial = nullptr;
		if (!OverrideMaterial.IsNull())
		{
			OutBaseMaterial = OverrideMaterial.LoadSynchronous();
			if (!OutBaseMaterial)
			{
				Result.Error = FString::Printf(
					TEXT("The VAT base material override '%s' could not be loaded."),
					*OverrideMaterial.ToString());
				return false;
			}
			return true;
		}

		const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>();
		const TSoftObjectPtr<UMaterialInterface> DefaultMaterial = Settings
			? Settings->DefaultVATBaseMaterial
			: TSoftObjectPtr<UMaterialInterface>();

		if (!DefaultMaterial.IsNull())
		{
			OutBaseMaterial = DefaultMaterial.LoadSynchronous();
		}

		if (!OutBaseMaterial)
		{
			const FString DefaultPath = DefaultMaterial.IsNull()
				? TEXT("<unset>")
				: DefaultMaterial.ToString();
			Result.Warnings.Add(FString::Printf(
				TEXT("Default VAT base material '%s' was not found; %s was created unparented. Assign a parent material before baking."),
				*DefaultPath,
				*MaterialInstanceName));
		}
		return true;
	}

	static UFluxPrimeAnimationData* CreateVATBundleAssets(
		IAssetTools& Tools,
		const FVATBundleTargets& Targets,
		UMaterialInterface* BaseMaterial,
		TArray<UObject*>& CreatedAssets)
	{
		UDataAssetFactory* DataAssetFactory = NewObject<UDataAssetFactory>();
		DataAssetFactory->DataAssetClass = UFluxPrimeAnimationData::StaticClass();
		UFluxPrimeAnimationData* AnimationData = Cast<UFluxPrimeAnimationData>(
			Tools.CreateAsset(Targets.DataAssetName, Targets.DataAssetFolder, UFluxPrimeAnimationData::StaticClass(), DataAssetFactory));
		if (!AnimationData)
		{
			return nullptr;
		}
		CreatedAssets.Add(AnimationData);

		UTexture2D* BonePositionTexture = FFluxPrimeAuthoringService::CreatePlaceholderVATTexture(
			Targets.SharedOutputFolder, Targets.BonePositionName, CreatedAssets);
		UTexture2D* BoneRotationTexture = BonePositionTexture
			? FFluxPrimeAuthoringService::CreatePlaceholderVATTexture(Targets.SharedOutputFolder, Targets.BoneRotationName, CreatedAssets)
			: nullptr;
		UTexture2D* BoneWeightTexture = BoneRotationTexture
			? FFluxPrimeAuthoringService::CreatePlaceholderVATTexture(Targets.LOD0OutputFolder, Targets.BoneWeightName, CreatedAssets)
			: nullptr;
		UMaterialInstanceConstant* MaterialInstance = BoneWeightTexture
			? FFluxPrimeAuthoringService::CreateVATMaterialInstance(Targets.LOD0OutputFolder, Targets.MaterialInstanceName, BaseMaterial, CreatedAssets)
			: nullptr;

		if (!BonePositionTexture || !BoneRotationTexture || !BoneWeightTexture || !MaterialInstance)
		{
			return nullptr;
		}

		AnimationData->Modify();
		AnimationData->Mode = EAnimToTextureMode::Bone;
		AnimationData->BonePositionTexture = BonePositionTexture;
		AnimationData->BoneRotationTexture = BoneRotationTexture;
		AnimationData->BoneWeightTexture = BoneWeightTexture;
		AnimationData->TargetMaterialInstances.Reset();
		AnimationData->TargetMaterialInstances.Add(MaterialInstance);
		return AnimationData;
	}

	// Rollback delegated to FFluxPrimeAuthoringService::RollbackCreatedAssets.
}

bool FFluxPrimeAuthoringService::ValidateDestinationPackages(TConstArrayView<FString> Packages, FString& OutError)
{
	for (const FString& Package : Packages)
	{
		if (!FPackageName::IsValidLongPackageName(Package) || FindPackage(nullptr, *Package) ||
			FPackageName::DoesPackageExist(Package))
		{
			OutError = TEXT("Invalid or occupied destination: ") + Package;
			return false;
		}
		FString Directory = FPaths::GetPath(FPackageName::LongPackageNameToFilename(Package));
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
			OutError = TEXT("Destination is not writable: ") + Package;
			return false;
		}
	}
	return true;
}

UTexture2D* FFluxPrimeAuthoringService::CreatePlaceholderVATTexture(
	const FString& FolderPath,
	const FString& AssetName,
	TArray<UObject*>& CreatedAssets)
{
	const FString PackageName = FolderPath / AssetName;
	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		return nullptr;
	}

	UTexture2D* Texture = NewObject<UTexture2D>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!Texture)
	{
		return nullptr;
	}

	const uint8 ZeroPixel[8] = {};
	Texture->Source.Init(1, 1, 1, 1, ETextureSourceFormat::TSF_RGBA16F, ZeroPixel);
	Texture->SRGB = false;
	Texture->MipGenSettings = TMGS_NoMipmaps;
	Texture->Filter = TF_Nearest;
	Texture->CompressionSettings = TC_HDR;
	Texture->PostEditChange();

	FAssetRegistryModule::AssetCreated(Texture);
	Texture->MarkPackageDirty();
	CreatedAssets.Add(Texture);
	return Texture;
}

UMaterialInstanceConstant* FFluxPrimeAuthoringService::CreateVATMaterialInstance(
	const FString& FolderPath,
	const FString& AssetName,
	UMaterialInterface* BaseMaterial,
	TArray<UObject*>& CreatedAssets)
{
	IAssetTools& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	UMaterialInstanceConstantFactoryNew* Factory = NewObject<UMaterialInstanceConstantFactoryNew>();
	Factory->InitialParent = BaseMaterial;
	UMaterialInstanceConstant* MaterialInstance = Cast<UMaterialInstanceConstant>(
		Tools.CreateAsset(AssetName, FolderPath, UMaterialInstanceConstant::StaticClass(), Factory));
	if (MaterialInstance)
	{
		CreatedAssets.Add(MaterialInstance);
	}
	return MaterialInstance;
}

void FFluxPrimeAuthoringService::RollbackCreatedAssets(
	TArray<UObject*>& CreatedAssets,
	TArray<FString>& OutRemainingPaths,
	FString& InOutError,
	const TCHAR* DefaultError)
{
	if (InOutError.IsEmpty())
	{
		InOutError = DefaultError;
	}
	TArray<TWeakObjectPtr<UObject>> Partial;
	for (UObject* Asset : CreatedAssets)
	{
		Partial.Add(Asset);
	}
	ObjectTools::DeleteObjectsUnchecked(CreatedAssets);
	for (const TWeakObjectPtr<UObject>& Asset : Partial)
	{
		if (Asset.IsValid() && Asset->IsAsset())
		{
			OutRemainingPaths.Add(Asset->GetPathName());
		}
	}
	if (!OutRemainingPaths.IsEmpty())
	{
		InOutError += TEXT(" Delete the reported remaining assets manually before retrying.");
	}
	CreatedAssets.Reset();
}

FFluxPrimeAuthoringResult FFluxPrimeAuthoringService::CreateDraft(const FFluxPrimeDraftRequest& Request)
{
	FFluxPrimeAuthoringResult Result;
	if (!FluxPrimeAuthoringPrivate::ValidateFolderAndName(
		Request.PackagePath,
		Request.Name,
		TEXT("Choose a writable folder beneath /Game for the draft assets."),
		Result.Error))
	{
		return Result;
	}
	UFluxPrimeBaseEntityConfiguration* IdentityTemplate = Request.IdentityTemplate.LoadSynchronous();
	if (!Request.IdentityTemplate.IsNull() && !IdentityTemplate)
	{
		Result.Error = TEXT("The Identity template could not be loaded.");
		return Result;
	}
	UFluxPrimeStateConfiguration* Template = Request.StateTemplate.LoadSynchronous();
	UFluxPrimeAnimationData* Animation = Request.Animation.LoadSynchronous();
	if ((!Request.StateTemplate.IsNull() && !Template) || (!Request.Animation.IsNull() && !Animation) ||
		(Request.bCreateVAT && !Request.Animation.IsNull()))
	{
		Result.Error = TEXT("Resolve the selected templates and choose either an existing VAT or a new VAT.");
		return Result;
	}

	// Resolve optional mesh, material, texture, and animation sequence inputs BEFORE creating any packages.
	USkeletalMesh* ResolvedSkeletalMesh = Request.SkeletalMesh.LoadSynchronous();
	if (!Request.SkeletalMesh.IsNull() && !ResolvedSkeletalMesh)
	{
		Result.Error = FString::Printf(TEXT("SkeletalMesh '%s' could not be loaded."), *Request.SkeletalMesh.ToString());
		return Result;
	}

	UStaticMesh* ResolvedStaticMesh = Request.StaticMesh.LoadSynchronous();
	if (!Request.StaticMesh.IsNull() && !ResolvedStaticMesh)
	{
		Result.Error = FString::Printf(TEXT("StaticMesh '%s' could not be loaded."), *Request.StaticMesh.ToString());
		return Result;
	}

	UMaterialInterface* ExplicitStaticLODBaseMaterial = Request.StaticLODBaseMaterial.LoadSynchronous();
	if (!Request.StaticLODBaseMaterial.IsNull() && !ExplicitStaticLODBaseMaterial)
	{
		Result.Error = FString::Printf(
			TEXT("StaticLODBaseMaterial '%s' could not be loaded."),
			*Request.StaticLODBaseMaterial.ToString());
		return Result;
	}

	UTexture2D* ResolvedAlbedoTexture = Request.DefaultAlbedoTexture.LoadSynchronous();
	if (!Request.DefaultAlbedoTexture.IsNull() && !ResolvedAlbedoTexture)
	{
		Result.Error = FString::Printf(
			TEXT("DefaultAlbedoTexture '%s' could not be loaded."),
			*Request.DefaultAlbedoTexture.ToString());
		return Result;
	}

	TArray<UAnimSequence*> ResolvedAnimSequences;
	ResolvedAnimSequences.Reserve(Request.AnimSequences.Num());
	for (const TSoftObjectPtr<UAnimSequence>& SeqPtr : Request.AnimSequences)
	{
		if (SeqPtr.IsNull())
		{
			continue;
		}
		UAnimSequence* Seq = SeqPtr.LoadSynchronous();
		if (!Seq)
		{
			Result.Error = FString::Printf(TEXT("AnimSequence '%s' could not be loaded."), *SeqPtr.ToString());
			return Result;
		}
		ResolvedAnimSequences.Add(Seq);
	}

	const bool bShouldGenerateStaticMesh = Request.bCreateVAT && (ResolvedSkeletalMesh != nullptr) && (ResolvedStaticMesh == nullptr);
	int32 PlannedLODCount = 1;
	TArray<FString> PreWarnings;

	if (bShouldGenerateStaticMesh)
	{
		const int32 MaxLODs = Request.bMirrorSkeletalMeshLODs ? MAX_STATIC_MESH_LODS : 1;
		if (!FFluxPrimeVATLODService::ValidateSkeletalMeshForMirroring(
			ResolvedSkeletalMesh,
			MaxLODs,
			PlannedLODCount,
			PreWarnings,
			Result.Error))
		{
			return Result;
		}
		if (!GEditor || GEditor->PlayWorld || !GEditor->GetEditorWorldContext().World())
		{
			Result.Error = TEXT("Auto-generating a StaticMesh from SkeletalMesh requires an active editor world outside PIE.");
			return Result;
		}
	}
	else if (Request.bCreateVAT && ResolvedStaticMesh != nullptr)
	{
		const int32 RawStaticLODs = FMath::Max(ResolvedStaticMesh->GetNumLODs(), ResolvedStaticMesh->GetNumSourceModels());
		PlannedLODCount = FMath::Clamp(RawStaticLODs, 1, MAX_STATIC_MESH_LODS);
		if (RawStaticLODs > MAX_STATIC_MESH_LODS)
		{
			PreWarnings.Add(FString::Printf(
				TEXT("StaticMesh '%s' has %d LODs; clamping provisioned VAT LODs to MAX_STATIC_MESH_LODS (%d)."),
				*ResolvedStaticMesh->GetName(),
				RawStaticLODs,
				MAX_STATIC_MESH_LODS));
		}

		// Guard v1 single-material-per-model rule up front for multi-LOD StaticMeshes.
		if (PlannedLODCount > 1)
		{
			int32 LOD0Sections = ResolvedStaticMesh->GetNumSections(0);
			if (ResolvedStaticMesh->IsMeshDescriptionValid(0))
			{
				if (const FMeshDescription* MD0 = ResolvedStaticMesh->GetMeshDescription(0))
				{
					LOD0Sections = FMath::Max(LOD0Sections, MD0->PolygonGroups().Num());
				}
			}
			if (LOD0Sections > 1)
			{
				Result.Error = FString::Printf(
					TEXT("StaticMesh '%s' has %d material sections on LOD 0. The current multi-LOD VAT automation version only supports 1 material per model."),
					*ResolvedStaticMesh->GetName(),
					LOD0Sections);
				return Result;
			}
		}
	}

	const bool bUseNonWPOLastLOD = Request.bCreateVAT && Request.bLastLODDisableWPO && PlannedLODCount >= 2;
	UMaterialInterface* ResolvedStaticLODParent = ExplicitStaticLODBaseMaterial;
	if (bUseNonWPOLastLOD && !ResolvedStaticLODParent)
	{
		if (const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>())
		{
			if (!Settings->DefaultStaticLODBaseMaterial.IsNull())
			{
				ResolvedStaticLODParent = Settings->DefaultStaticLODBaseMaterial.LoadSynchronous();
				if (!ResolvedStaticLODParent)
				{
					Result.Error = FString::Printf(
						TEXT("DefaultStaticLODBaseMaterial '%s' in Project Settings could not be loaded."),
						*Settings->DefaultStaticLODBaseMaterial.ToString());
					return Result;
				}
			}
		}
		if (!ResolvedStaticLODParent)
		{
			Result.Error = TEXT("bLastLODDisableWPO is enabled for a multi-LOD draft, but neither StaticLODBaseMaterial nor Project Settings DefaultStaticLODBaseMaterial is assigned.");
			return Result;
		}
	}

	const FString StateAssetName = TEXT("DA_") + Request.Name + TEXT("_State");
	const FString IdentityAssetName = TEXT("DA_") + Request.Name + TEXT("_Identity");
	const FString StaticMeshAssetName = TEXT("SM_") + Request.Name;
	TArray<FString> DestinationPackages = {
		Request.PackagePath / StateAssetName,
		Request.PackagePath / IdentityAssetName
	};

	FluxPrimeAuthoringPrivate::FVATBundleTargets VATTargets;
	if (Request.bCreateVAT)
	{
		VATTargets = FluxPrimeAuthoringPrivate::BuildVATBundleTargets(Request.PackagePath, Request.Name, Request.bUseVATSubfolder);
		VATTargets.AppendPackages(DestinationPackages);

		if (bShouldGenerateStaticMesh)
		{
			DestinationPackages.Add(Request.PackagePath / StaticMeshAssetName);
		}

		for (int32 LODIndex = 1; LODIndex < PlannedLODCount; ++LODIndex)
		{
			const FString LODFolder = VATTargets.SharedOutputFolder / FString::Printf(TEXT("LOD%d"), LODIndex);
			const bool bIsNonWPO = bUseNonWPOLastLOD && (LODIndex == PlannedLODCount - 1);
			if (!bIsNonWPO)
			{
				DestinationPackages.Add(LODFolder / FString::Printf(TEXT("TX_%s_BoneWeight_LOD%d"), *Request.Name, LODIndex));
			}
			const FString MIName = bIsNonWPO
				? FString::Printf(TEXT("MI_%s_VAT_LOD%d_NoWPO"), *Request.Name, LODIndex)
				: FString::Printf(TEXT("MI_%s_VAT_LOD%d"), *Request.Name, LODIndex);
			DestinationPackages.Add(LODFolder / MIName);
		}
	}

	if (!FFluxPrimeAuthoringService::ValidateDestinationPackages(DestinationPackages, Result.Error))
	{
		return Result;
	}

	Result.Warnings.Append(PreWarnings);

	UMaterialInterface* VATBaseMaterial = nullptr;
	if (Request.bCreateVAT)
	{
		if (!FluxPrimeAuthoringPrivate::ResolveVATBaseMaterial(
			Request.VATBaseMaterialOverride,
			VATTargets.MaterialInstanceName,
			VATBaseMaterial,
			Result))
		{
			return Result;
		}
	}

	IAssetTools& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	auto CreateDataAsset = [&](const FString& AssetName, UClass* Class, UObject* Source) -> UObject*
	{
		UObject* Asset;
		if (Source)
		{
			Asset = Tools.DuplicateAsset(AssetName, Request.PackagePath, Source);
		}
		else
		{
			UDataAssetFactory* Factory = NewObject<UDataAssetFactory>();
			Factory->DataAssetClass = Class;
			Asset = Tools.CreateAsset(AssetName, Request.PackagePath, Class, Factory);
		}
		if (Asset)
		{
			Result.CreatedAssets.Add(Asset);
		}
		return Asset;
	};

	auto RollbackDraft = [&Result]() -> FFluxPrimeAuthoringResult
	{
		FFluxPrimeAuthoringService::RollbackCreatedAssets(
			Result.CreatedAssets,
			Result.RemainingPaths,
			Result.Error,
			TEXT("Draft creation failed. Operation-owned partial assets were scheduled for cleanup."));
		return Result;
	};

	UClass* IdentityClass = nullptr;
	if (IdentityTemplate)
	{
		IdentityClass = IdentityTemplate->GetClass();
	}
	else if (const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>())
	{
		UFluxPrimeBaseEntityConfiguration* SettingsTemplate = Settings->IdentityTemplate.LoadSynchronous();
		const FName Domain = SettingsTemplate ? SettingsTemplate->GetDomainName() : NAME_None;
		if (!Domain.IsNone())
		{
			if (const FFluxPrimeDomainDescriptor* Descriptor =
				FFluxPrimeStateMachineRegistry::Get().FindDomain(Domain))
			{
				if (Descriptor->GetDefaultIdentityClass)
				{
					IdentityClass = Descriptor->GetDefaultIdentityClass();
				}
			}
		}
	}
	if (!IdentityClass)
	{
		IdentityClass = UFluxPrimeEntityConfiguration::StaticClass();
	}

	UFluxPrimeStateConfiguration* State = Cast<UFluxPrimeStateConfiguration>(
		CreateDataAsset(StateAssetName, UFluxPrimeStateConfiguration::StaticClass(), Template));
	UFluxPrimeBaseEntityConfiguration* Identity = State
		? Cast<UFluxPrimeBaseEntityConfiguration>(CreateDataAsset(IdentityAssetName, IdentityClass, IdentityTemplate))
		: nullptr;
	if (Identity && Request.bCreateVAT)
	{
		Animation = FluxPrimeAuthoringPrivate::CreateVATBundleAssets(Tools, VATTargets, VATBaseMaterial, Result.CreatedAssets);
	}

	if (!State || !Identity || (Request.bCreateVAT && !Animation))
	{
		return RollbackDraft();
	}

	// Auto-generate SM_<Name> from SkeletalMesh when requested and wire all DA_<Name>_VAT fields + VAT/LOD0..N/ assets.
	if (Request.bCreateVAT && Animation)
	{
		TArray<float> MirroredScreenSizes;
		if (bShouldGenerateStaticMesh)
		{
			const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>();
			const bool bGenLM = Settings ? Settings->bDefaultVATGenerateLightmapUVs : true;
			const int32 LMIndex = Settings ? Settings->DefaultVATLightmapUVIndex : 2;
			TArray<FString> MirrorWarnings;
			FString MirrorError;
			UStaticMesh* GeneratedMesh = FFluxPrimeVATLODService::MirrorSkeletalMeshToStaticMesh(
				ResolvedSkeletalMesh,
				Request.PackagePath,
				StaticMeshAssetName,
				Request.bMirrorSkeletalMeshLODs,
				/*UVChannel=*/1,
				Request.bLastLODDisableWPO,
				bGenLM,
				LMIndex,
				Result.CreatedAssets,
				MirroredScreenSizes,
				MirrorWarnings,
				MirrorError);
			Result.Warnings.Append(MirrorWarnings);
			if (!GeneratedMesh)
			{
				Result.Error = MirrorError;
				return RollbackDraft();
			}
			ResolvedStaticMesh = GeneratedMesh;
		}

		Animation->Modify();
		Animation->Mode = EAnimToTextureMode::Bone;
		Animation->SkeletalMesh = ResolvedSkeletalMesh;
		Animation->SkeletalLODIndex = 0;
		Animation->StaticMesh = ResolvedStaticMesh;
		Animation->StaticLODIndex = 0;
		Animation->UVChannel = 1;
		Animation->bLastLODDisableWPO = Request.bLastLODDisableWPO;
		if (ExplicitStaticLODBaseMaterial)
		{
			Animation->StaticLODBaseMaterial = ExplicitStaticLODBaseMaterial;
		}

		if (!ResolvedAnimSequences.IsEmpty())
		{
			Animation->AnimSequences.Reset();
			for (UAnimSequence* Seq : ResolvedAnimSequences)
			{
				FAnimToTextureAnimSequenceInfo SeqInfo;
				SeqInfo.bEnabled = true;
				SeqInfo.AnimSequence = Seq;
				Animation->AnimSequences.Add(SeqInfo);
			}
		}

		if (bShouldGenerateStaticMesh && !MirroredScreenSizes.IsEmpty())
		{
			Animation->LODSettings.SetNum(MirroredScreenSizes.Num());
			for (int32 LODIndex = 0; LODIndex < MirroredScreenSizes.Num(); ++LODIndex)
			{
				Animation->LODSettings[LODIndex].PercentTriangles = 1.0f;
				Animation->LODSettings[LODIndex].ScreenSize = MirroredScreenSizes[LODIndex];
			}
		}
		else if (ResolvedStaticMesh != nullptr && PlannedLODCount > 1)
		{
			TArray<FString> PopWarnings;
			FString PopError;
			if (!FFluxPrimeVATLODService::PopulateLODSettingsFromMesh(Animation, PopWarnings, PopError))
			{
				Result.Error = PopError;
				return RollbackDraft();
			}
			Result.Warnings.Append(PopWarnings);
		}

		// Provision VAT/LOD0..N/ (TX_*_BoneWeight_LOD<n>, MI_*_VAT_LOD<n> / _NoWPO), apply DefaultAlbedoTexture,
		// and bind all Material Slots & Sections on ResolvedStaticMesh even when AnimSequences is empty or !bAutoBakeVAT.
		if (PlannedLODCount > 1 || ResolvedAlbedoTexture != nullptr || ResolvedStaticMesh != nullptr)
		{
			FFluxPrimeVATLODProvisionRequest ProvReq;
			ProvReq.DataAsset = Animation;
			ProvReq.StaticMesh = ResolvedStaticMesh;
			ProvReq.AnimatedLODBaseMaterialOverride = VATBaseMaterial;
			ProvReq.StaticLODBaseMaterialOverride = ResolvedStaticLODParent;
			ProvReq.DefaultAlbedoTexture = ResolvedAlbedoTexture;
			ProvReq.bBindStaticMeshSlots = (ResolvedStaticMesh != nullptr);

			const FFluxPrimeVATLODProvisionResult ProvRes = FFluxPrimeVATLODService::ProvisionVATLODAssets(
				ProvReq,
				Result.CreatedAssets);
			Result.Warnings.Append(ProvRes.Warnings);
			if (!ProvRes.bSucceeded)
			{
				Result.Error = ProvRes.Error;
				return RollbackDraft();
			}
		}
	}

	// Wire Animation and Mesh slots on DA_<Name>_Identity via neutral GetConfigurationReferences/SetConfigurationReference.
	TArray<FFluxPrimeConfigReference> References;
	Identity->GetConfigurationReferences(References);

	if (Animation)
	{
		const bool bHasAnimationSlot = References.ContainsByPredicate(
			[](const FFluxPrimeConfigReference& Reference)
			{
				return Reference.Slot == FName(TEXT("Animation"));
			});
		if (bHasAnimationSlot)
		{
			FString ReferenceError;
			if (!Identity->SetConfigurationReference(FName(TEXT("Animation")), Animation, ReferenceError))
			{
				Result.Error = ReferenceError;
				return RollbackDraft();
			}
		}
	}

	if (ResolvedStaticMesh)
	{
		const bool bHasMeshSlot = References.ContainsByPredicate(
			[](const FFluxPrimeConfigReference& Reference)
			{
				return Reference.Slot == FName(TEXT("Mesh"));
			});
		if (bHasMeshSlot)
		{
			FString ReferenceError;
			if (!Identity->SetConfigurationReference(FName(TEXT("Mesh")), ResolvedStaticMesh, ReferenceError))
			{
				Result.Error = ReferenceError;
				return RollbackDraft();
			}
		}
	}

	Identity->Modify();
	Identity->Identity = FName(*Request.Name);
	Identity->StateIdentity = State;

	// Optional immediate auto-bake when AnimSequences is non-empty AND bAutoBakeVAT is requested.
	if (Request.bCreateVAT && Animation && !ResolvedAnimSequences.IsEmpty() && Request.bAutoBakeVAT)
	{
		const FFluxPrimeVATLODResult BakeResult = FFluxPrimeVATLODService::BuildAndBakeLODs(
			Animation,
			FFluxPrimeVATBakeOptions::FromSettings());
		for (UObject* BakeCreated : BakeResult.CreatedAssets)
		{
			if (BakeCreated)
			{
				Result.CreatedAssets.AddUnique(BakeCreated);
			}
		}
		Result.Warnings.Append(BakeResult.Warnings);
		if (!BakeResult.bSucceeded)
		{
			Result.Error = FString::Printf(
				TEXT("Auto-bake failed after creating draft: %s"),
				*FString::Join(BakeResult.Errors, TEXT("; ")));
			return RollbackDraft();
		}
	}

	for (UObject* Asset : Result.CreatedAssets)
	{
		if (Asset)
		{
			Asset->MarkPackageDirty();
		}
	}
	Result.bSucceeded = true;
	return Result;
}

FFluxPrimeAuthoringResult FFluxPrimeAuthoringService::CreateVATBundle(const FFluxPrimeVATBundleRequest& Request)
{
	FFluxPrimeAuthoringResult Result;
	if (!FluxPrimeAuthoringPrivate::ValidateFolderAndName(
		Request.PackagePath,
		Request.Name,
		TEXT("Choose a writable folder beneath /Game for the VAT bundle assets."),
		Result.Error))
	{
		return Result;
	}

	const FluxPrimeAuthoringPrivate::FVATBundleTargets Targets =
		FluxPrimeAuthoringPrivate::BuildVATBundleTargets(Request.PackagePath, Request.Name, Request.bUseVATSubfolder);

	TArray<FString> DestinationPackages;
	Targets.AppendPackages(DestinationPackages);
	if (!FFluxPrimeAuthoringService::ValidateDestinationPackages(DestinationPackages, Result.Error))
	{
		return Result;
	}

	UMaterialInterface* BaseMaterial = nullptr;
	if (!FluxPrimeAuthoringPrivate::ResolveVATBaseMaterial(
		Request.BaseMaterialOverride,
		Targets.MaterialInstanceName,
		BaseMaterial,
		Result))
	{
		return Result;
	}

	IAssetTools& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	UFluxPrimeAnimationData* AnimationData =
		FluxPrimeAuthoringPrivate::CreateVATBundleAssets(Tools, Targets, BaseMaterial, Result.CreatedAssets);

	if (!AnimationData)
	{
		RollbackCreatedAssets(
			Result.CreatedAssets,
			Result.RemainingPaths,
			Result.Error,
			TEXT("VAT bundle creation failed. Operation-owned partial assets were scheduled for cleanup."));
		return Result;
	}

	for (UObject* Asset : Result.CreatedAssets)
	{
		Asset->MarkPackageDirty();
	}
	Result.bSucceeded = true;
	return Result;
}

FFluxPrimeAuthoringResult FFluxPrimeAuthoringService::Register(const FFluxPrimeResolvedProfile& Context,
	UFluxPrimeBaseEntityConfiguration* Identity, int32 PoolCapacity)
{
	FFluxPrimeAuthoringResult Result;
	int32 MaxPoolCapacity = 32767;
	if (Identity)
	{
		if (const FFluxPrimeDomainDescriptor* Descriptor =
			FFluxPrimeStateMachineRegistry::Get().FindDomain(Identity->GetDomainName()))
		{
			MaxPoolCapacity = FMath::Max(1, Descriptor->Limits.MaxPoolCapacity);
		}
	}
	if (!Context.IsComplete() || Context.HasErrors() || !Identity || PoolCapacity < 1 || PoolCapacity > MaxPoolCapacity)
	{
		Result.Error = FString::Printf(
			TEXT("Resolve a complete profile, select an entity identity, and set pool capacity between 1 and %d."),
			MaxPoolCapacity);
		return Result;
	}
	if (GEditor && GEditor->PlayWorld)
	{
		Result.Error = TEXT("Stop PIE before changing the catalog.");
		return Result;
	}
	UFluxPrimeEntityCatalogConfiguration* Catalog = Context.EntityCatalog.Get();
	const FString PackageName = Catalog->GetOutermost()->GetName();
	if (!PackageName.StartsWith(TEXT("/Game/")) ||
		IFileManager::Get().IsReadOnly(*FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension())))
	{
		Result.Error = TEXT("Choose a writable catalog in project content.");
		return Result;
	}
	UFluxPrimeEntityCatalogConfiguration* Candidate = DuplicateObject<UFluxPrimeEntityCatalogConfiguration>(Catalog, GetTransientPackage());
	FFluxPrimeArchetypeEntityCatalog Entry;
	Entry.EntityIdentity = Identity;
	Entry.TotalEntityOnPool = PoolCapacity;
	Candidate->ArchetypeEntityCatalog.Add(Entry);
	Result.Validation = FFluxPrimeValidationService::ValidateCandidateCatalog(Context, Candidate);
	if (Result.Validation.HasErrors())
	{
		Result.Error = Result.Validation.ToSummary();
		return Result;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("FluxPrime", "RegisterIdentity", "Register identity to catalog"));
	Catalog->SetFlags(RF_Transactional);
	Catalog->Modify();
	Catalog->ArchetypeEntityCatalog.Add(Entry);
	Catalog->PostEditChange();
	Catalog->MarkPackageDirty();
	Result.bSucceeded = true;
	return Result;
}
