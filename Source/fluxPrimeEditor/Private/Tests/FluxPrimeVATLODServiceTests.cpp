// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimToTextureDataAsset.h"
#include "Authoring/FluxPrimeAuthoringService.h"
#include "Authoring/FluxPrimeVATLODService.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "ObjectTools.h"
#include "OverlappingCorners.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshOperations.h"
#include "StaticMeshResources.h"
#include "UObject/Package.h"

namespace FluxPrimeVATLODTestPrivate
{
	static bool ContainsSubstring(const TArray<FString>& Messages, const TCHAR* Substring)
	{
		return Messages.ContainsByPredicate([Substring](const FString& Msg)
		{
			return Msg.Contains(Substring);
		});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeVATLODValidationGuardsTest,
	"FluxPrime.Editor.VATLOD.ValidationGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeVATLODValidationGuardsTest::RunTest(const FString& Parameters)
{
	const FFluxPrimeVATBakeOptions Options = FFluxPrimeVATBakeOptions::FromSettings();
	UFluxPrimeEditorSettings* Settings = GetMutableDefault<UFluxPrimeEditorSettings>();
	if (!TestNotNull(TEXT("Editor settings CDO is available"), Settings))
	{
		return false;
	}
	const TSoftObjectPtr<UMaterialInterface> SavedStaticBase = Settings->DefaultStaticLODBaseMaterial;
	ON_SCOPE_EXIT
	{
		Settings->DefaultStaticLODBaseMaterial = SavedStaticBase;
	};
	Settings->DefaultStaticLODBaseMaterial.Reset();

	// 1. Null DataAsset
	{
		const FFluxPrimeVATLODResult Result = FFluxPrimeVATLODService::ValidateForMultiLODBake(nullptr, Options);
		TestFalse(TEXT("Null DataAsset rejected"), Result.bSucceeded);
		TestTrue(TEXT("Null DataAsset error reported"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("DataAsset is null")));
	}

	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* TransientPkg = NewObject<UPackage>(nullptr,
		*FString::Printf(TEXT("/Game/FluxPrimeAutomation/VATLODValidation_%s"), *Suffix),
		RF_Transient);
	TransientPkg->AddToRoot();
	ON_SCOPE_EXIT
	{
		if (TransientPkg)
		{
			TransientPkg->RemoveFromRoot();
			TransientPkg->MarkAsGarbage();
		}
	};

	UFluxPrimeAnimationData* DataAsset = NewObject<UFluxPrimeAnimationData>(TransientPkg, TEXT("DA_Unit_VAT"));
	DataAsset->Mode = EAnimToTextureMode::Bone;

	// 2. Empty LODSettings triggers graceful single-LOD fallback
	{
		const FFluxPrimeVATLODResult Result = FFluxPrimeVATLODService::ValidateForMultiLODBake(DataAsset, Options);
		TestTrue(TEXT("Empty LODSettings flags single-LOD fallback"), Result.bUsedSingleLODFallback);
		TestFalse(TEXT("Empty DataAsset still fails base single-LOD validation"), Result.bSucceeded);
	}

	// 3. Mode, index, UVChannel, max LOD count, monotonicity, and missing StaticLODBaseMaterial checks
	{
		DataAsset->Mode = EAnimToTextureMode::Vertex;
		DataAsset->SkeletalLODIndex = 1;
		DataAsset->StaticLODIndex = 2;
		DataAsset->UVChannel = 4;
		DataAsset->bLastLODDisableWPO = true;

		DataAsset->LODSettings.Reset();
		FFluxPrimeVATLODSettings Bad0;
		Bad0.PercentTriangles = 0.8f;
		Bad0.ScreenSize = 0.5f;
		FFluxPrimeVATLODSettings Bad1;
		Bad1.PercentTriangles = 0.9f; // Increasing relative to LOD 0
		Bad1.ScreenSize = 0.5f;       // Not strictly decreasing
		DataAsset->LODSettings = { Bad0, Bad1 };

		const FFluxPrimeVATLODResult Result = FFluxPrimeVATLODService::ValidateForMultiLODBake(DataAsset, Options);
		TestFalse(TEXT("Invalid multi-LOD configuration rejected"), Result.bSucceeded);
		TestFalse(TEXT("Non-empty LODSettings does not use single-LOD fallback"), Result.bUsedSingleLODFallback);
		TestTrue(TEXT("Rejects Vertex mode"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("Bone mode only")));
		TestTrue(TEXT("Rejects SkeletalLODIndex != 0"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("SkeletalMesh LODIndex = 0")));
		TestTrue(TEXT("Rejects StaticLODIndex != 0"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("StaticMesh LODIndex = 0")));
		TestTrue(TEXT("Rejects UVChannel > 3"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("UVChannel between 0 and 3")));
		TestTrue(TEXT("Rejects LODSettings[0].PercentTriangles != 1.0"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("LODSettings[0].PercentTriangles must be 1.0")));
		TestTrue(TEXT("Rejects increasing PercentTriangles"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("cannot exceed LODSettings[0].PercentTriangles")));
		TestTrue(TEXT("Rejects non-monotonic ScreenSize"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("must be strictly less than LODSettings[0].ScreenSize")));
		TestTrue(TEXT("Rejects missing StaticLODBaseMaterial when bLastLODDisableWPO is true"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("StaticLODBaseMaterial")));
	}

	// 4. Exceeding MAX_STATIC_MESH_LODS rejected
	{
		DataAsset->Mode = EAnimToTextureMode::Bone;
		DataAsset->SkeletalLODIndex = 0;
		DataAsset->StaticLODIndex = 0;
		DataAsset->UVChannel = 1;
		DataAsset->bLastLODDisableWPO = false;
		DataAsset->LODSettings.SetNum(MAX_STATIC_MESH_LODS + 1);
		for (int32 i = 0; i < DataAsset->LODSettings.Num(); ++i)
		{
			DataAsset->LODSettings[i].PercentTriangles = 1.0f / static_cast<float>(i + 1);
			DataAsset->LODSettings[i].ScreenSize = 1.0f - (0.05f * static_cast<float>(i));
		}

		const FFluxPrimeVATLODResult Result = FFluxPrimeVATLODService::ValidateForMultiLODBake(DataAsset, Options);
		TestFalse(TEXT("Overflow LOD count rejected"), Result.bSucceeded);
		TestTrue(TEXT("Reports MAX_STATIC_MESH_LODS overflow"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("StaticMesh supports at most")));
	}

	// 5. Multi-section LOD 0 mesh (NumSections > 1) explicitly rejected with "1 material per model" notice
	UStaticMesh* EngineCube = Cast<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")).TryLoad());
	UMaterialInterface* EngineBase = Cast<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")).TryLoad());
	if (TestNotNull(TEXT("Engine Cube loads"), EngineCube) && TestNotNull(TEXT("Engine BasicShapeMaterial loads"), EngineBase))
	{
		UStaticMesh* MultiSectionMesh = DuplicateObject<UStaticMesh>(EngineCube, TransientPkg, TEXT("SM_MultiSection"));
		if (TestNotNull(TEXT("MultiSectionMesh duplicated"), MultiSectionMesh))
		{
			FMeshDescription MultiMD;
			if (TestTrue(TEXT("LOD 0 MeshDescription clones"), MultiSectionMesh->CloneMeshDescription(0, MultiMD)))
			{
				const FPolygonGroupID SecondGroup = MultiMD.CreatePolygonGroup();
				FStaticMeshAttributes Attrs(MultiMD);
				Attrs.GetPolygonGroupMaterialSlotNames()[SecondGroup] = FName(TEXT("SecondSlot"));
				MultiSectionMesh->CreateMeshDescription(0, MoveTemp(MultiMD));
				MultiSectionMesh->CommitMeshDescription(0);

				UMaterialInstanceConstant* LOD0MI = NewObject<UMaterialInstanceConstant>(TransientPkg, TEXT("MI_LOD0"));
				LOD0MI->SetParentEditorOnly(EngineBase);

				DataAsset->StaticMesh = MultiSectionMesh;
				DataAsset->TargetMaterialInstances = { LOD0MI };
				DataAsset->bLastLODDisableWPO = true;
				DataAsset->StaticLODBaseMaterial = EngineBase; // Same base material as LOD 0 -> warning check
				DataAsset->LODSettings.Reset();

				FFluxPrimeVATLODSettings L0;
				L0.PercentTriangles = 1.0f;
				L0.ScreenSize = 1.0f;
				FFluxPrimeVATLODSettings L1;
				L1.PercentTriangles = 0.5f;
				L1.ScreenSize = 0.25f;
				DataAsset->LODSettings = { L0, L1 };

				const FFluxPrimeVATLODResult Result = FFluxPrimeVATLODService::ValidateForMultiLODBake(DataAsset, Options);
				TestFalse(TEXT("Multi-section LOD 0 StaticMesh rejected"), Result.bSucceeded);
				TestTrue(TEXT("Error explicitly states 1 material per model limitation"),
					FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("only supports 1 material per model")));
				TestFalse(TEXT("Valid StaticLODBaseMaterial clears missing StaticLODBaseMaterial error"),
					FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("neither StaticLODBaseMaterial")));
				TestTrue(TEXT("Warning emitted when StaticLODBaseMaterial matches LOD 0 WPO base material"),
					FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Warnings, TEXT("shares the same base material as LOD 0")));
			}
		}
	}

	// 6. Incompatible asset class occupying VAT/LOD1/TX_*_BoneWeight_LOD1 is rejected before mutation
	{
		const FString CollisionPkgName = FString::Printf(
			TEXT("/Game/FluxPrimeAutomation/VAT/LOD1/TX_Unit_BoneWeight_LOD1"));
		UPackage* CollisionPkg = NewObject<UPackage>(nullptr, *CollisionPkgName, RF_Transient);
		UFluxPrimeAnimationData* WrongAsset = NewObject<UFluxPrimeAnimationData>(CollisionPkg, TEXT("TX_Unit_BoneWeight_LOD1"));
		ON_SCOPE_EXIT
		{
			if (CollisionPkg)
			{
				CollisionPkg->MarkAsGarbage();
			}
		};

		DataAsset->bLastLODDisableWPO = false;
		const FFluxPrimeVATLODResult Result = FFluxPrimeVATLODService::ValidateForMultiLODBake(DataAsset, Options);
		TestFalse(TEXT("Incompatible asset at VAT/LOD1 destination rejected"), Result.bSucceeded);
		TestTrue(TEXT("Reports class mismatch at VAT/LOD1 BoneWeight path"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("instead of expected 'Texture2D'")));
		TestTrue(TEXT("Existing wrong-class asset untouched"), IsValid(WrongAsset));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeVATLODReductionCompactionTest,
	"FluxPrime.Editor.VATLOD.MeshReductionCompactionAndUVs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeVATLODReductionCompactionTest::RunTest(const FString& Parameters)
{
	UStaticMesh* EngineSphere = Cast<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Sphere.Sphere")).TryLoad());
	if (!TestNotNull(TEXT("Engine Sphere loads for reduction test"), EngineSphere))
	{
		return false;
	}

	FMeshDescription BaseMD;
	if (!TestTrue(TEXT("Sphere LOD 0 MeshDescription clones"), EngineSphere->CloneMeshDescription(0, BaseMD)))
	{
		return false;
	}

	FStaticMeshOperations::ComputeTriangleTangentsAndNormals(BaseMD, THRESH_POINTS_ARE_SAME);
	FOverlappingCorners OverlappingCorners;
	FStaticMeshOperations::FindOverlappingCorners(OverlappingCorners, BaseMD, THRESH_POINTS_ARE_SAME);

	FMeshReductionSettings ReductionSettings = EngineSphere->GetSourceModel(0).ReductionSettings;
	ReductionSettings.PercentTriangles = 0.35f;
	ReductionSettings.PercentVertices = 1.0f;
	ReductionSettings.MaxDeviation = 0.0f;
	ReductionSettings.BaseLODModel = 0;
	ReductionSettings.TerminationCriterion = EStaticMeshReductionTerimationCriterion::Triangles;

	FMeshDescription ReducedMD;
	float OutMaxDeviation = 0.0f;
	FString Error;
	const bool bReduced = FFluxPrimeVATLODService::ReduceStaticMeshLODFromBase(
		BaseMD,
		OverlappingCorners,
		ReductionSettings,
		/*MinUVChannels=*/2,
		ReducedMD,
		OutMaxDeviation,
		Error);

	TestTrue(*FString::Printf(TEXT("Mesh reduction succeeded (%s)"), *Error), bReduced);
	TestTrue(TEXT("Reduced mesh has > 0 triangles"), ReducedMD.Triangles().Num() > 0);
	TestTrue(TEXT("Reduced mesh has fewer triangles than LOD 0"),
		ReducedMD.Triangles().Num() < BaseMD.Triangles().Num());
	TestFalse(TEXT("Reduced MeshDescription is compacted (contiguous VertexIDs)"), ReducedMD.NeedsCompact());

	FStaticMeshConstAttributes ReducedAttrs(ReducedMD);
	const TVertexInstanceAttributesConstRef<FVector2f> UVs = ReducedAttrs.GetVertexInstanceUVs();
	TestTrue(TEXT("Reduced MeshDescription has valid UV attribute"), UVs.IsValid());
	if (UVs.IsValid())
	{
		TestTrue(TEXT("Reduced MeshDescription has at least 2 UV channels (UV0 + UV1)"), UVs.GetNumChannels() >= 2);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeVATLODMaterialSlotsTest,
	"FluxPrime.Editor.VATLOD.MaterialSlotsAndSectionBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeVATLODMaterialSlotsTest::RunTest(const FString& Parameters)
{
	UStaticMesh* EngineCube = Cast<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")).TryLoad());
	if (!TestNotNull(TEXT("Engine Cube loads"), EngineCube))
	{
		return false;
	}

	UPackage* TransientPkg = NewObject<UPackage>(nullptr,
		*FString::Printf(TEXT("/Temp/FluxPrimeVATLODSlots_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)),
		RF_Transient);
	TransientPkg->AddToRoot();
	ON_SCOPE_EXIT
	{
		if (TransientPkg)
		{
			TransientPkg->RemoveFromRoot();
			TransientPkg->MarkAsGarbage();
		}
	};

	UStaticMesh* Mesh = DuplicateObject<UStaticMesh>(EngineCube, TransientPkg, TEXT("SM_SlotsTest"));
	if (!TestNotNull(TEXT("Mesh duplicated"), Mesh))
	{
		return false;
	}

	// Prepare 4 LODs and customize LOD 0 section rendering flags to verify preservation.
	Mesh->SetNumSourceModels(4);
	for (int32 LODIndex = 1; LODIndex < 4; ++LODIndex)
	{
		FMeshDescription CopyMD;
		Mesh->CloneMeshDescription(0, CopyMD);
		Mesh->CreateMeshDescription(LODIndex, MoveTemp(CopyMD));
		Mesh->CommitMeshDescription(LODIndex);
	}

	FMeshSectionInfo LOD0Info = Mesh->GetSectionInfoMap().Get(0, 0);
	LOD0Info.bCastShadow = false;
	LOD0Info.bEnableCollision = false;
	LOD0Info.bAffectDistanceFieldLighting = false;
	Mesh->GetSectionInfoMap().Set(0, 0, LOD0Info);

	UMaterialInstanceConstant* MI0 = NewObject<UMaterialInstanceConstant>(TransientPkg, TEXT("MI_LOD0"));
	UMaterialInstanceConstant* MI1 = NewObject<UMaterialInstanceConstant>(TransientPkg, TEXT("MI_LOD1"));
	UMaterialInstanceConstant* MI2 = NewObject<UMaterialInstanceConstant>(TransientPkg, TEXT("MI_LOD2"));
	UMaterialInstanceConstant* MI3 = NewObject<UMaterialInstanceConstant>(TransientPkg, TEXT("MI_LOD3_NoWPO"));

	const TArray<FName> SlotNames = {
		FName(TEXT("VAT_LOD0")),
		FName(TEXT("VAT_LOD1")),
		FName(TEXT("VAT_LOD2")),
		FName(TEXT("VAT_LOD3_NoWPO"))
	};
	const TArray<UMaterialInterface*> SlotMaterials = { MI0, MI1, MI2, MI3 };

	FString Error;
	TestTrue(TEXT("First slot/section bind succeeds"),
		FFluxPrimeVATLODService::EnsureStaticMeshMaterialSlotsAndBindSections(Mesh, SlotNames, SlotMaterials, 4, Error));

	const int32 SlotCountAfterFirst = Mesh->GetStaticMaterials().Num();
	TestTrue(TEXT("At least 4 distinct material slots exist"), SlotCountAfterFirst >= 4);

	TSet<int32> UsedSlotIndices;
	for (int32 LODIndex = 0; LODIndex < 4; ++LODIndex)
	{
		const FMeshSectionInfo Info = Mesh->GetSectionInfoMap().Get(LODIndex, 0);
		UsedSlotIndices.Add(Info.MaterialIndex);
		TestEqual(*FString::Printf(TEXT("LOD %d section 0 maps to expected MI"), LODIndex),
			Mesh->GetMaterial(Info.MaterialIndex), SlotMaterials[LODIndex]);
		TestFalse(*FString::Printf(TEXT("LOD %d preserves bCastShadow = false"), LODIndex), Info.bCastShadow);
		TestFalse(*FString::Printf(TEXT("LOD %d preserves bEnableCollision = false"), LODIndex), Info.bEnableCollision);
		TestFalse(*FString::Printf(TEXT("LOD %d preserves bAffectDistanceFieldLighting = false"), LODIndex), Info.bAffectDistanceFieldLighting);
	}
	TestEqual(TEXT("All 4 LODs map to distinct Material Slot indices"), UsedSlotIndices.Num(), 4);

	// Idempotent re-run must not append duplicate slots
	TestTrue(TEXT("Repeated slot/section bind succeeds"),
		FFluxPrimeVATLODService::EnsureStaticMeshMaterialSlotsAndBindSections(Mesh, SlotNames, SlotMaterials, 4, Error));
	TestEqual(TEXT("Re-running bind adds zero duplicate material slots"), Mesh->GetStaticMaterials().Num(), SlotCountAfterFirst);

	// Shrinking LOD count cleans up stale SectionInfoMap entries
	TestTrue(TEXT("Shrinking LOD count to 2 succeeds"),
		FFluxPrimeVATLODService::EnsureStaticMeshMaterialSlotsAndBindSections(Mesh, SlotNames, SlotMaterials, 2, Error));
	TestFalse(TEXT("Stale LOD 2 section entry removed"), Mesh->GetSectionInfoMap().IsValidSection(2, 0));
	TestFalse(TEXT("Stale LOD 3 section entry removed"), Mesh->GetSectionInfoMap().IsValidSection(3, 0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeVATLODCopyGlobalParamsTest,
	"FluxPrime.Editor.VATLOD.CopyGlobalMaterialParameters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeVATLODCopyGlobalParamsTest::RunTest(const FString& Parameters)
{
	UMaterialInterface* EngineBase = Cast<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")).TryLoad());
	if (!TestNotNull(TEXT("Engine BasicShapeMaterial loads"), EngineBase))
	{
		return false;
	}

	UPackage* TransientPkg = NewObject<UPackage>(nullptr,
		*FString::Printf(TEXT("/Temp/FluxPrimeVATLODParams_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)),
		RF_Transient);
	TransientPkg->AddToRoot();
	ON_SCOPE_EXIT
	{
		if (TransientPkg)
		{
			TransientPkg->RemoveFromRoot();
			TransientPkg->MarkAsGarbage();
		}
	};

	UMaterialInstanceConstant* SourceMI = NewObject<UMaterialInstanceConstant>(TransientPkg, TEXT("MI_Source"));
	UMaterialInstanceConstant* DestMI = NewObject<UMaterialInstanceConstant>(TransientPkg, TEXT("MI_Dest"));
	SourceMI->SetParentEditorOnly(EngineBase);
	DestMI->SetParentEditorOnly(EngineBase);

	TArray<FMaterialParameterInfo> VectorInfos;
	TArray<FGuid> VectorGuids;
	EngineBase->GetAllVectorParameterInfo(VectorInfos, VectorGuids);

	const FMaterialParameterInfo* GlobalVectorInfo = VectorInfos.FindByPredicate([](const FMaterialParameterInfo& Info)
	{
		return Info.Association == EMaterialParameterAssociation::GlobalParameter;
	});

	if (TestNotNull(TEXT("BasicShapeMaterial exposes a GlobalParameter vector parameter"), GlobalVectorInfo))
	{
		const FLinearColor ExpectedColor(0.25f, 0.5f, 0.75f, 1.0f);
		SourceMI->SetVectorParameterValueEditorOnly(*GlobalVectorInfo, ExpectedColor);
		// Also set an unrelated VAT parameter name to verify VAT params are never copied
		SourceMI->SetVectorParameterValueEditorOnly(
			FMaterialParameterInfo(AnimToTextureParamNames::MinBBox, EMaterialParameterAssociation::GlobalParameter, INDEX_NONE),
			FLinearColor(1.0f, 2.0f, 3.0f, 1.0f));

		const int32 CopiedCount = FFluxPrimeVATLODService::CopyGlobalMaterialParameters(SourceMI, DestMI);
		TestEqual(TEXT("Copied exactly 1 matching global vector parameter"), CopiedCount, 1);

		FLinearColor ActualColor = FLinearColor::Black;
		const bool bFoundOverride = DestMI->GetVectorParameterValue(
			FHashedMaterialParameterInfo(*GlobalVectorInfo),
			ActualColor,
			/*bOveriddenOnly=*/true);
		TestTrue(TEXT("DestMI received overridden global vector parameter"), bFoundOverride);
		TestTrue(TEXT("DestMI vector value matches SourceMI"), ActualColor.Equals(ExpectedColor, KINDA_SMALL_NUMBER));

		FLinearColor UnusedMinBBox = FLinearColor::Black;
		TestFalse(TEXT("VAT parameter names are excluded from global parameter copy"),
			DestMI->GetVectorParameterValue(
				FHashedMaterialParameterInfo(AnimToTextureParamNames::MinBBox, EMaterialParameterAssociation::GlobalParameter, INDEX_NONE),
				UnusedMinBBox,
				/*bOveriddenOnly=*/true));
	}

	// Null / unparented guards return 0 safely
	UMaterialInstanceConstant* UnparentedMI = NewObject<UMaterialInstanceConstant>(TransientPkg, TEXT("MI_Unparented"));
	TestEqual(TEXT("Null SourceMI copies 0 parameters"), FFluxPrimeVATLODService::CopyGlobalMaterialParameters(nullptr, DestMI), 0);
	TestEqual(TEXT("Unparented DestMI copies 0 parameters"), FFluxPrimeVATLODService::CopyGlobalMaterialParameters(SourceMI, UnparentedMI), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeVATLODPopulateFromMeshTest,
	"FluxPrime.Editor.VATLOD.EmptyLODSettingsAndPopulateFromMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeVATLODPopulateFromMeshTest::RunTest(const FString& Parameters)
{
	UStaticMesh* EngineCube = Cast<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")).TryLoad());
	if (!TestNotNull(TEXT("Engine Cube loads"), EngineCube))
	{
		return false;
	}

	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* TestPkg = CreatePackage(
		*FString::Printf(TEXT("/Game/FluxPrimeAutomation/VATLODPopulate_%s"), *Suffix));
	TestPkg->SetDirtyFlag(false);
	TestPkg->AddToRoot();
	ON_SCOPE_EXIT
	{
		if (TestPkg)
		{
			TestPkg->SetDirtyFlag(false);
			TestPkg->RemoveFromRoot();
			TestPkg->MarkAsGarbage();
		}
	};

	UStaticMesh* MultiLODMesh = DuplicateObject<UStaticMesh>(EngineCube, TestPkg, TEXT("SM_MultiLOD"));
	if (!TestNotNull(TEXT("MultiLODMesh duplicated"), MultiLODMesh))
	{
		return false;
	}

	// Author 4 LODs with non-monotonic / duplicate ScreenSizes to prove strict monotonicity sanitization.
	MultiLODMesh->SetNumSourceModels(4);
	MultiLODMesh->GetSourceModel(0).ScreenSize = 1.0f;
	MultiLODMesh->GetSourceModel(1).ScreenSize = 0.5f;
	MultiLODMesh->GetSourceModel(2).ScreenSize = 0.5f; // Duplicate -> must be strictly reduced
	MultiLODMesh->GetSourceModel(3).ScreenSize = 0.0f; // Zero -> must be sanitized cleanly

	UFluxPrimeAnimationData* DataAsset = NewObject<UFluxPrimeAnimationData>(TestPkg, TEXT("DA_MultiLOD_VAT"), RF_Public | RF_Standalone);
	DataAsset->Mode = EAnimToTextureMode::Bone;
	DataAsset->StaticMesh = MultiLODMesh;

	// 1. InspectMeshLODCounts reports multi-LOD source
	const FFluxPrimeVATLODMeshInspection Inspection = FFluxPrimeVATLODService::InspectMeshLODCounts(DataAsset);
	TestEqual(TEXT("InspectMeshLODCounts sees 4 StaticMesh LODs"), Inspection.StaticMeshLODCount, 4);
	TestTrue(TEXT("bHasMultiLODSource is true"), Inspection.bHasMultiLODSource);

	// 2. Empty LODSettings with multi-LOD mesh MUST NOT silently fall back when bAutoPopulateLODSettingsFromMesh == false
	FFluxPrimeVATBakeOptions DefaultOptions = FFluxPrimeVATBakeOptions::FromSettings();
	TestFalse(TEXT("bAutoPopulateLODSettingsFromMesh defaults to false"), DefaultOptions.bAutoPopulateLODSettingsFromMesh);
	{
		const FFluxPrimeVATLODResult Result = FFluxPrimeVATLODService::ValidateForMultiLODBake(DataAsset, DefaultOptions);
		TestFalse(TEXT("Validation rejects silent fallback on multi-LOD mesh"), Result.bSucceeded);
		TestFalse(TEXT("Did not flag single-LOD fallback"), Result.bUsedSingleLODFallback);
		TestTrue(TEXT("Explains LODSettings is empty while mesh has multiple LODs"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("LODSettings is empty")));
		TestTrue(TEXT("DataAsset LODSettings was not mutated by ValidateForMultiLODBake"), DataAsset->LODSettings.IsEmpty());
	}

	// 3. ValidateForMultiLODBake with bAutoPopulateLODSettingsFromMesh == true stays read-only (does not mutate DataAsset)
	{
		FFluxPrimeVATBakeOptions AutoOptions = DefaultOptions;
		AutoOptions.bAutoPopulateLODSettingsFromMesh = true;
		const FFluxPrimeVATLODResult Result = FFluxPrimeVATLODService::ValidateForMultiLODBake(DataAsset, AutoOptions);
		TestFalse(TEXT("Preview validation clears the empty-LODSettings error"),
			FluxPrimeVATLODTestPrivate::ContainsSubstring(Result.Errors, TEXT("LODSettings is empty")));
		TestTrue(TEXT("Read-only ValidateForMultiLODBake still leaves DataAsset->LODSettings empty"), DataAsset->LODSettings.IsEmpty());
	}

	// 4. PopulateLODSettingsFromMesh populates 4 entries with PercentTriangles = 1.0f and strictly decreasing ScreenSize (> 0.0001f)
	TArray<FString> Warnings;
	FString Error;
	const bool bPopulated = FFluxPrimeVATLODService::PopulateLODSettingsFromMesh(DataAsset, Warnings, Error);
	TestTrue(*FString::Printf(TEXT("PopulateLODSettingsFromMesh succeeded (%s)"), *Error), bPopulated);
	TestEqual(TEXT("Populated 4 LODSettings entries"), DataAsset->LODSettings.Num(), 4);
	TestTrue(TEXT("DataAsset package marked dirty"), DataAsset->GetOutermost()->IsDirty());
	for (int32 i = 0; i < DataAsset->LODSettings.Num(); ++i)
	{
		TestTrue(*FString::Printf(TEXT("LODSettings[%d].PercentTriangles == 1.0f"), i),
			FMath::IsNearlyEqual(DataAsset->LODSettings[i].PercentTriangles, 1.0f, KINDA_SMALL_NUMBER));
		TestTrue(*FString::Printf(TEXT("LODSettings[%d].ScreenSize >= 0.0f"), i),
			DataAsset->LODSettings[i].ScreenSize >= 0.0f);
		if (i > 0)
		{
			TestTrue(*FString::Printf(TEXT("LODSettings[%d].ScreenSize strictly < prev by > 0.0001f"), i),
				DataAsset->LODSettings[i].ScreenSize < DataAsset->LODSettings[i - 1].ScreenSize - 0.0001f);
		}
	}

	// 5. Single-LOD mesh still uses single-LOD fallback cleanly when LODSettings is empty
	UStaticMesh* SingleLODMesh = DuplicateObject<UStaticMesh>(EngineCube, TestPkg, TEXT("SM_SingleLOD"));
	SingleLODMesh->SetNumSourceModels(1);
	DataAsset->StaticMesh = SingleLODMesh;
	DataAsset->LODSettings.Reset();
	{
		const FFluxPrimeVATLODResult Result = FFluxPrimeVATLODService::ValidateForMultiLODBake(DataAsset, DefaultOptions);
		TestTrue(TEXT("Single-LOD mesh cleanly falls back to single-LOD validation"), Result.bUsedSingleLODFallback);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeVATLODProvisionAndMirrorValidationTest,
	"FluxPrime.Editor.VATLOD.ProvisionAndMirrorValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeVATLODProvisionAndMirrorValidationTest::RunTest(const FString& Parameters)
{
	// 1. DefaultVATAlbedoParameterName defaults to "Texture"
	const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>();
	if (!TestNotNull(TEXT("Editor settings available"), Settings))
	{
		return false;
	}
	TestEqual(TEXT("DefaultVATAlbedoParameterName defaults to Texture"),
		Settings->DefaultVATAlbedoParameterName, FName(TEXT("Texture")));

	// 2. Shared ProvisionVATLODAssets creates VAT/LOD1..N/ assets (with _NoWPO on last LOD), wires StaticMesh slots, and is idempotent
	UStaticMesh* EngineCube = Cast<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")).TryLoad());
	UMaterialInterface* EngineBase = Cast<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")).TryLoad());
	if (!TestNotNull(TEXT("Engine Cube loads"), EngineCube) || !TestNotNull(TEXT("Engine BasicShapeMaterial loads"), EngineBase))
	{
		return false;
	}

	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Folder = TEXT("/Game/FluxPrimeAutomation");
	const FString EntityName = TEXT("Prov_") + Suffix;

	FFluxPrimeVATBundleRequest BundleReq;
	BundleReq.PackagePath = Folder;
	BundleReq.Name = EntityName;
	BundleReq.bUseVATSubfolder = true;
	BundleReq.BaseMaterialOverride = EngineBase;
	FFluxPrimeAuthoringResult BundleResult = FFluxPrimeAuthoringService::CreateVATBundle(BundleReq);
	TArray<UObject*> AllCreated = BundleResult.CreatedAssets;

	UPackage* TempMeshPkg = CreatePackage(*FString::Printf(TEXT("/Game/FluxPrimeAutomation/TempProvMesh_%s"), *Suffix));
	TempMeshPkg->AddToRoot();
	ON_SCOPE_EXIT
	{
		if (!AllCreated.IsEmpty())
		{
			ObjectTools::DeleteObjectsUnchecked(AllCreated);
		}
		if (TempMeshPkg)
		{
			TempMeshPkg->SetDirtyFlag(false);
			TempMeshPkg->RemoveFromRoot();
			TempMeshPkg->MarkAsGarbage();
		}
	};

	if (!TestTrue(*FString::Printf(TEXT("Base VAT bundle created (%s)"), *BundleResult.Error), BundleResult.bSucceeded))
	{
		return false;
	}

	UFluxPrimeAnimationData* DataAsset = nullptr;
	for (UObject* Obj : BundleResult.CreatedAssets)
	{
		if (auto* DA = Cast<UFluxPrimeAnimationData>(Obj))
		{
			DataAsset = DA;
			break;
		}
	}
	if (!TestNotNull(TEXT("Bundle DataAsset found"), DataAsset))
	{
		return false;
	}

	UStaticMesh* MultiMesh = DuplicateObject<UStaticMesh>(EngineCube, TempMeshPkg, TEXT("SM_Prov"));
	MultiMesh->SetNumSourceModels(3);
	DataAsset->StaticMesh = MultiMesh;
	DataAsset->bLastLODDisableWPO = true;
	DataAsset->StaticLODBaseMaterial = EngineBase;
	DataAsset->LODSettings.SetNum(3);
	DataAsset->LODSettings[0].PercentTriangles = 1.0f;
	DataAsset->LODSettings[0].ScreenSize = 1.0f;
	DataAsset->LODSettings[1].PercentTriangles = 0.5f;
	DataAsset->LODSettings[1].ScreenSize = 0.5f;
	DataAsset->LODSettings[2].PercentTriangles = 0.25f;
	DataAsset->LODSettings[2].ScreenSize = 0.1f;

	// Put a GlobalParameter vector override on LOD 0 MI so we can verify propagation to newly created LOD1 & LOD2_NoWPO MIs
	UMaterialInstanceConstant* LOD0MI = DataAsset->TargetMaterialInstances[0].LoadSynchronous();
	TArray<FMaterialParameterInfo> VecInfos;
	TArray<FGuid> VecGuids;
	EngineBase->GetAllVectorParameterInfo(VecInfos, VecGuids);
	const FMaterialParameterInfo* GlobalVec = VecInfos.FindByPredicate([](const FMaterialParameterInfo& Info)
	{
		return Info.Association == EMaterialParameterAssociation::GlobalParameter;
	});
	const FLinearColor SeedColor(0.2f, 0.4f, 0.8f, 1.0f);
	if (LOD0MI && GlobalVec)
	{
		LOD0MI->SetVectorParameterValueEditorOnly(*GlobalVec, SeedColor);
	}

	FFluxPrimeVATLODProvisionRequest ProvReq;
	ProvReq.DataAsset = DataAsset;
	ProvReq.StaticMesh = MultiMesh;
	ProvReq.bBindStaticMeshSlots = true;

	const int32 CreatedBefore = AllCreated.Num();
	const FFluxPrimeVATLODProvisionResult ProvRes1 = FFluxPrimeVATLODService::ProvisionVATLODAssets(ProvReq, AllCreated);
	TestTrue(*FString::Printf(TEXT("ProvisionVATLODAssets succeeded (%s)"), *ProvRes1.Error), ProvRes1.bSucceeded);
	// LOD1 creates TX + MI (2); LOD2_NoWPO creates MI only (1) => +3 newly created assets
	TestEqual(TEXT("Provision created exactly 3 new assets (LOD1 TX+MI, LOD2 NoWPO MI)"), AllCreated.Num() - CreatedBefore, 3);
	TestEqual(TEXT("3 resolved MIs"), ProvRes1.ResolvedMaterialInstances.Num(), 3);
	TestNotNull(TEXT("LOD1 BoneWeight wired"), DataAsset->LODSettings[1].BoneWeightTexture.LoadSynchronous());
	TestTrue(TEXT("LOD2 NoWPO BoneWeight left unset"), DataAsset->LODSettings[2].BoneWeightTexture.IsNull());

	if (UMaterialInstanceConstant* LOD2MI = DataAsset->LODSettings[2].MaterialInstance.LoadSynchronous())
	{
		TestTrue(TEXT("LOD2 MI ends with _LOD2_NoWPO"), LOD2MI->GetName().EndsWith(TEXT("_LOD2_NoWPO")));
		if (GlobalVec)
		{
			FLinearColor CopiedColor = FLinearColor::Black;
			TestTrue(TEXT("LOD2 NoWPO MI inherited global color override on first creation"),
				LOD2MI->GetVectorParameterValue(FHashedMaterialParameterInfo(*GlobalVec), CopiedColor, /*bOveriddenOnly=*/true));
			TestTrue(TEXT("LOD2 NoWPO MI color matches seed"), CopiedColor.Equals(SeedColor, KINDA_SMALL_NUMBER));

			// Mutate LOD2 MI before second provisioning pass to prove idempotency preserves existing overrides
			const FLinearColor CustomLOD2Color(0.9f, 0.1f, 0.1f, 1.0f);
			LOD2MI->SetVectorParameterValueEditorOnly(*GlobalVec, CustomLOD2Color);

			const int32 CreatedBeforeSecond = AllCreated.Num();
			const FFluxPrimeVATLODProvisionResult ProvRes2 = FFluxPrimeVATLODService::ProvisionVATLODAssets(ProvReq, AllCreated);
			TestTrue(TEXT("Idempotent second ProvisionVATLODAssets succeeded"), ProvRes2.bSucceeded);
			TestEqual(TEXT("Second pass created 0 duplicate assets"), AllCreated.Num(), CreatedBeforeSecond);

			FLinearColor PreservedColor = FLinearColor::Black;
			LOD2MI->GetVectorParameterValue(FHashedMaterialParameterInfo(*GlobalVec), PreservedColor, /*bOveriddenOnly=*/true);
			TestTrue(TEXT("Second pass preserved custom LOD2 override"), PreservedColor.Equals(CustomLOD2Color, KINDA_SMALL_NUMBER));
		}
	}

	// Verify StaticMesh Material Slots & SectionInfoMap bound for all 3 LODs
	TestEqual(TEXT("StaticMesh has 3 material slots"), MultiMesh->GetStaticMaterials().Num(), 3);
	for (int32 LODIdx = 0; LODIdx < 3; ++LODIdx)
	{
		const FMeshSectionInfo Info = MultiMesh->GetSectionInfoMap().Get(LODIdx, 0);
		TestEqual(*FString::Printf(TEXT("StaticMesh LOD %d section 0 bound to slot %d"), LODIdx, LODIdx),
			Info.MaterialIndex, LODIdx);
	}

	// 3. ValidateSkeletalMeshForMirroring & ExtractSkeletalMeshLODScreenSizes (pure headless tests)
	USkeletalMesh* SyntheticSkel = NewObject<USkeletalMesh>(TempMeshPkg, TEXT("SK_Synthetic"));
	{
		int32 Count = 0;
		TArray<FString> Warns;
		FString Err;
		TestFalse(TEXT("Empty SkeletalMesh rejected"),
			FFluxPrimeVATLODService::ValidateSkeletalMeshForMirroring(SyntheticSkel, MAX_STATIC_MESH_LODS, Count, Warns, Err));
	}

	// Add 3 LODInfos with duplicate/non-monotonic ScreenSizes and 1 section on LOD0, 2 sections on LOD1
	FSkeletalMeshModel* ImportedModel = SyntheticSkel->GetImportedModel();
	if (TestNotNull(TEXT("Synthetic SkeletalMesh ImportedModel available"), ImportedModel))
	{
		for (int32 i = 0; i < 3; ++i)
		{
			FSkeletalMeshLODInfo& LODInfo = SyntheticSkel->AddLODInfo();
			LODInfo.ScreenSize = (i == 0) ? 1.0f : 0.4f; // Duplicate 0.4 on LOD1 & LOD2
			FSkeletalMeshLODModel* LODModel = new FSkeletalMeshLODModel();
			LODModel->Sections.AddDefaulted(1);
			ImportedModel->LODModels.Add(LODModel);
		}

		// All 3 LODs have 1 section -> valid
		{
			int32 Count = 0;
			TArray<FString> Warns;
			FString Err;
			TestTrue(*FString::Printf(TEXT("Single-section 3-LOD SkeletalMesh passes mirror validation (%s)"), *Err),
				FFluxPrimeVATLODService::ValidateSkeletalMeshForMirroring(SyntheticSkel, MAX_STATIC_MESH_LODS, Count, Warns, Err));
			TestEqual(TEXT("Mirrored LOD count is 3"), Count, 3);
		}

		// ExtractSkeletalMeshLODScreenSizes produces strictly decreasing values
		TArray<float> ExtractedSizes;
		TestTrue(TEXT("ExtractSkeletalMeshLODScreenSizes succeeds"),
			FFluxPrimeVATLODService::ExtractSkeletalMeshLODScreenSizes(SyntheticSkel, 3, ExtractedSizes));
		TestEqual(TEXT("Extracted 3 ScreenSizes"), ExtractedSizes.Num(), 3);
		TestTrue(TEXT("LOD1 ScreenSize < LOD0"), ExtractedSizes[1] < ExtractedSizes[0] - 0.0001f);
		TestTrue(TEXT("LOD2 ScreenSize < LOD1"), ExtractedSizes[2] < ExtractedSizes[1] - 0.0001f);

		// Add a second section on LOD 1 -> MUST be rejected with "1 material per model"
		ImportedModel->LODModels[1].Sections.AddDefaulted(1);
		{
			int32 Count = 0;
			TArray<FString> Warns;
			FString Err;
			TestFalse(TEXT("Multi-section LOD 1 SkeletalMesh rejected before package creation"),
				FFluxPrimeVATLODService::ValidateSkeletalMeshForMirroring(SyntheticSkel, MAX_STATIC_MESH_LODS, Count, Warns, Err));
			TestTrue(TEXT("Error explains 1 material per model limit"),
				Err.Contains(TEXT("1 material per model")));
		}
	}

	return true;
}

#endif
