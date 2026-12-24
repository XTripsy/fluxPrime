// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Authoring/FluxPrimeVATBakeService.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "UObject/Package.h"

namespace FluxPrimeVATBakeTestPrivate
{
	static bool ContainsErrorSubstring(const TArray<FString>& Errors, const TCHAR* Substring)
	{
		return Errors.ContainsByPredicate([Substring](const FString& Error)
		{
			return Error.Contains(Substring);
		});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeVATBakeValidationDiagnosticsTest,
	"FluxPrime.Editor.VATBake.ValidationDiagnostics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeVATBakeValidationDiagnosticsTest::RunTest(const FString& Parameters)
{
	const FFluxPrimeVATBakeOptions DefaultOptions = FFluxPrimeVATBakeOptions::FromSettings();
	TestTrue(TEXT("bConfigureLightmapIndex defaults to true"), DefaultOptions.bConfigureLightmapIndex);
	if (const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>())
	{
		TestEqual(TEXT("FromSettings reads LightmapUVIndex"), DefaultOptions.LightmapUVIndex, Settings->DefaultVATLightmapUVIndex);
		TestEqual(TEXT("FromSettings reads bGenerateLightmapUVs"), DefaultOptions.bGenerateLightmapUVs, Settings->bDefaultVATGenerateLightmapUVs);
		TestEqual(TEXT("FromSettings reads ParameterAssociation"),
			static_cast<int32>(DefaultOptions.ParameterAssociation),
			static_cast<int32>(Settings->DefaultVATParameterAssociation.GetValue()));
	}

	// 1. Null DataAsset
	{
		const FFluxPrimeVATBakeResult Result = FFluxPrimeVATBakeService::ValidateForBake(nullptr, DefaultOptions);
		TestFalse(TEXT("Null DataAsset rejected"), Result.bSucceeded);
		TestTrue(TEXT("Null DataAsset reports clear error"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("DataAsset is null")));
		TestFalse(TEXT("Failure summary is non-empty"), Result.ToSummary().IsEmpty());
	}

	UPackage* TransientPkg = NewObject<UPackage>(nullptr,
		*FString::Printf(TEXT("/Temp/FluxPrimeVATBakeValidation_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)),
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

	// 2. Empty Bone-mode DataAsset catches all missing inputs before any AnimToTexture check() can fire
	UFluxPrimeAnimationData* DataAsset = NewObject<UFluxPrimeAnimationData>(TransientPkg, TEXT("DA_ValidationTest"));
	DataAsset->Mode = EAnimToTextureMode::Bone;
	DataAsset->UVChannel = 2;

	FFluxPrimeVATBakeOptions ConflictOptions = DefaultOptions;
	ConflictOptions.LightmapUVIndex = 2;
	ConflictOptions.bGenerateLightmapUVs = true;

	{
		const FFluxPrimeVATBakeResult Result = FFluxPrimeVATBakeService::ValidateForBake(DataAsset, ConflictOptions);
		TestFalse(TEXT("Empty Bone DataAsset rejected"), Result.bSucceeded);
		TestTrue(TEXT("Reports missing SkeletalMesh"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("SkeletalMesh")));
		TestTrue(TEXT("Reports missing StaticMesh"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("StaticMesh")));
		TestTrue(TEXT("Reports UVChannel == LightmapUVIndex conflict"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("conflicts with LightmapUVIndex")));
		TestTrue(TEXT("Reports missing AnimSequence"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("AnimSequence")));
		TestTrue(TEXT("Reports missing BonePositionTexture"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("BonePositionTexture")));
		TestTrue(TEXT("Reports missing BoneRotationTexture"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("BoneRotationTexture")));
		TestTrue(TEXT("Reports missing BoneWeightTexture"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("BoneWeightTexture")));
		TestTrue(TEXT("Reports missing TargetMaterialInstances"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("TargetMaterialInstances")));
	}

	// 2b. Disabling bConfigureLightmapIndex skips lightmap UV conflict checks for reduced LODs
	{
		FFluxPrimeVATBakeOptions ReducedLODOptions = ConflictOptions;
		ReducedLODOptions.bConfigureLightmapIndex = false;
		const FFluxPrimeVATBakeResult Result = FFluxPrimeVATBakeService::ValidateForBake(DataAsset, ReducedLODOptions);
		TestFalse(TEXT("Empty DataAsset still rejected when bConfigureLightmapIndex is false"), Result.bSucceeded);
		TestFalse(TEXT("No UVChannel/LightmapUVIndex conflict reported when bConfigureLightmapIndex is false"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("conflicts with LightmapUVIndex")));
	}

	// 3. Unparented vs parented TargetMaterialInstances
	UMaterialInstanceConstant* UnparentedMI = NewObject<UMaterialInstanceConstant>(TransientPkg, TEXT("MI_Unparented"));
	DataAsset->TargetMaterialInstances = { UnparentedMI };
	DataAsset->UVChannel = 1;
	{
		const FFluxPrimeVATBakeResult Result = FFluxPrimeVATBakeService::ValidateForBake(DataAsset, ConflictOptions);
		TestFalse(TEXT("Unparented MI rejected"), Result.bSucceeded);
		TestFalse(TEXT("Distinct UVChannel clears UV conflict error"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("conflicts with LightmapUVIndex")));
		TestTrue(TEXT("Reports unparented MI"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("no valid parent material")));
	}

	UMaterialInterface* EngineBase = Cast<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")).TryLoad());
	if (TestNotNull(TEXT("Engine BasicShapeMaterial loads"), EngineBase))
	{
		UMaterialInstanceConstant* ParentedMI = NewObject<UMaterialInstanceConstant>(TransientPkg, TEXT("MI_Parented"));
		ParentedMI->SetParentEditorOnly(EngineBase);

		FFluxPrimeVATBakeOptions OverrideOptions = ConflictOptions;
		OverrideOptions.TargetMaterialOverrides = { ParentedMI };
		const FFluxPrimeVATBakeResult Result = FFluxPrimeVATBakeService::ValidateForBake(DataAsset, OverrideOptions);
		TestFalse(TEXT("Parented MI override clears missing-parent error"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("no valid parent material")));
		TestFalse(TEXT("Parented MI override clears missing-targets error"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("TargetMaterialInstances")));
	}

	// 4. Vertex mode validates vertex textures instead of bone textures
	DataAsset->Mode = EAnimToTextureMode::Vertex;
	{
		const FFluxPrimeVATBakeResult Result = FFluxPrimeVATBakeService::ValidateForBake(DataAsset, ConflictOptions);
		TestFalse(TEXT("Empty Vertex DataAsset rejected"), Result.bSucceeded);
		TestTrue(TEXT("Reports missing VertexPositionTexture"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("VertexPositionTexture")));
		TestTrue(TEXT("Reports missing VertexNormalTexture"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("VertexNormalTexture")));
		TestFalse(TEXT("Vertex mode does not report BoneWeightTexture"),
			FluxPrimeVATBakeTestPrivate::ContainsErrorSubstring(Result.Errors, TEXT("BoneWeightTexture")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeVATBakeSyncDataAnimationsTest,
	"FluxPrime.Editor.VATBake.SyncDataAnimations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeVATBakeSyncDataAnimationsTest::RunTest(const FString& Parameters)
{
	UPackage* TransientPkg = NewObject<UPackage>(nullptr,
		*FString::Printf(TEXT("/Temp/FluxPrimeVATBakeSync_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)),
		RF_Transient);
	ON_SCOPE_EXIT
	{
		if (TransientPkg)
		{
			TransientPkg->MarkAsGarbage();
		}
	};

	UFluxPrimeAnimationData* DataAsset = NewObject<UFluxPrimeAnimationData>(TransientPkg, TEXT("DA_SyncTest"));
	DataAsset->NumFrames = 75;

	FAnimToTextureAnimInfo Clip0;
	Clip0.StartFrame = 0;
	Clip0.EndFrame = 29;
	FAnimToTextureAnimInfo Clip1;
	Clip1.StartFrame = 30;
	Clip1.EndFrame = 74;
	DataAsset->Animations = { Clip0, Clip1 };

	FFluxPrimeAnimationDefinition Def0;
	Def0.AnimationIndex = 0;
	Def0.AnimationStartFrame = 99;
	Def0.AnimationEndFrame = 99;
	FFluxPrimeAnimationVariant& Def0Variant = Def0.Variants.AddDefaulted_GetRef();
	Def0Variant.AnimationIndex = 0;
	Def0Variant.AnimationStartFrame = 99;
	Def0Variant.AnimationEndFrame = 99;

	FFluxPrimeAnimationDefinition Def1;
	Def1.AnimationIndex = 1;
	Def1.AnimationStartFrame = 0;
	Def1.AnimationEndFrame = 0;
	FFluxPrimeAnimationVariant& Def1Variant = Def1.Variants.AddDefaulted_GetRef();
	Def1Variant.AnimationIndex = 1;
	Def1Variant.AnimationStartFrame = 0;
	Def1Variant.AnimationEndFrame = 0;

	FFluxPrimeAnimationDefinition DefOutOfBoundsHigh;
	DefOutOfBoundsHigh.AnimationIndex = 5;
	DefOutOfBoundsHigh.AnimationStartFrame = 12;
	DefOutOfBoundsHigh.AnimationEndFrame = 24;

	FFluxPrimeAnimationDefinition DefOutOfBoundsNeg;
	DefOutOfBoundsNeg.AnimationIndex = -1;
	DefOutOfBoundsNeg.AnimationStartFrame = 7;
	DefOutOfBoundsNeg.AnimationEndFrame = 14;

	DataAsset->DataAnimations = { Def0, Def1, DefOutOfBoundsHigh, DefOutOfBoundsNeg };

	TArray<int32> OutOfRangeEntries = { 999 };
	DataAsset->SyncDataAnimationsFromClips(&OutOfRangeEntries);

	TestEqual(TEXT("Entry 0 start synced from Clip 0"), DataAsset->DataAnimations[0].AnimationStartFrame, 0);
	TestEqual(TEXT("Entry 0 end synced from Clip 0"), DataAsset->DataAnimations[0].AnimationEndFrame, 29);
	TestEqual(TEXT("Entry 0 Variant 0 start synced from Clip 0"), DataAsset->DataAnimations[0].Variants[0].AnimationStartFrame, 0);
	TestEqual(TEXT("Entry 0 Variant 0 end synced from Clip 0"), DataAsset->DataAnimations[0].Variants[0].AnimationEndFrame, 29);
	TestEqual(TEXT("Entry 1 start synced from Clip 1"), DataAsset->DataAnimations[1].AnimationStartFrame, 30);
	TestEqual(TEXT("Entry 1 end synced from Clip 1"), DataAsset->DataAnimations[1].AnimationEndFrame, 74);
	TestEqual(TEXT("Entry 1 Variant 0 start synced from Clip 1"), DataAsset->DataAnimations[1].Variants[0].AnimationStartFrame, 30);
	TestEqual(TEXT("Entry 1 Variant 0 end synced from Clip 1"), DataAsset->DataAnimations[1].Variants[0].AnimationEndFrame, 74);

	TestEqual(TEXT("Out-of-range high start retained for diagnosis"), DataAsset->DataAnimations[2].AnimationStartFrame, 12);
	TestEqual(TEXT("Out-of-range high end retained for diagnosis"), DataAsset->DataAnimations[2].AnimationEndFrame, 24);
	TestEqual(TEXT("Out-of-range negative start retained for diagnosis"), DataAsset->DataAnimations[3].AnimationStartFrame, 7);
	TestEqual(TEXT("Out-of-range negative end retained for diagnosis"), DataAsset->DataAnimations[3].AnimationEndFrame, 14);

	TestEqual(TEXT("OutOfRangeEntries reset and populated with 2 invalid indices"), OutOfRangeEntries.Num(), 2);
	if (OutOfRangeEntries.Num() == 2)
	{
		TestEqual(TEXT("First out-of-range entry is index 2"), OutOfRangeEntries[0], 2);
		TestEqual(TEXT("Second out-of-range entry is index 3"), OutOfRangeEntries[1], 3);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeVATBakeEnsureLightmapUVTest,
	"FluxPrime.Editor.VATBake.EnsureLightmapUVChannels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeVATBakeEnsureLightmapUVTest::RunTest(const FString& Parameters)
{
	// Guard checks on invalid inputs
	TestEqual(TEXT("Null StaticMesh adds 0 channels"),
		FFluxPrimeVATBakeService::EnsureUVChannelsForLightmap(nullptr, 0, 2), 0);

	UStaticMesh* EngineCube = Cast<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")).TryLoad());
	if (!TestNotNull(TEXT("Engine BasicShapes Cube loads"), EngineCube))
	{
		return false;
	}

	UPackage* TransientPkg = NewObject<UPackage>(nullptr,
		*FString::Printf(TEXT("/Temp/FluxPrimeVATBakeUV_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)),
		RF_Transient);
	ON_SCOPE_EXIT
	{
		if (TransientPkg)
		{
			TransientPkg->MarkAsGarbage();
		}
	};

	UStaticMesh* MeshCopy = DuplicateObject<UStaticMesh>(EngineCube, TransientPkg, TEXT("SM_UVTestCopy"));
	if (!TestNotNull(TEXT("Duplicated StaticMesh created"), MeshCopy))
	{
		return false;
	}

	TestEqual(TEXT("Negative LightmapUVIndex adds 0 channels"),
		FFluxPrimeVATBakeService::EnsureUVChannelsForLightmap(MeshCopy, 0, -1), 0);
	TestEqual(TEXT("Invalid LODIndex adds 0 channels"),
		FFluxPrimeVATBakeService::EnsureUVChannelsForLightmap(MeshCopy, 99, 2), 0);

	const int32 InitialChannels = MeshCopy->GetNumUVChannels(0);
	TestTrue(TEXT("Duplicated cube starts with at least 1 UV channel"), InitialChannels >= 1);

	// Ensure LightmapUVIndex = 2 requires at least 3 UV channels (indices 0, 1, 2).
	const int32 ExpectedAddedForIndex2 = FMath::Max(0, 3 - InitialChannels);
	const int32 AddedForIndex2 = FFluxPrimeVATBakeService::EnsureUVChannelsForLightmap(MeshCopy, 0, 2);
	TestEqual(TEXT("Added expected UV channels for LightmapUVIndex 2"), AddedForIndex2, ExpectedAddedForIndex2);
	TestTrue(TEXT("Mesh now has at least 3 UV channels for LightmapUVIndex 2"), MeshCopy->GetNumUVChannels(0) >= 3);

	// Idempotent when already satisfied
	TestEqual(TEXT("Repeated call for LightmapUVIndex 2 adds 0 channels"),
		FFluxPrimeVATBakeService::EnsureUVChannelsForLightmap(MeshCopy, 0, 2), 0);

	// Exact boundary case (NumUVChannels == LightmapUVIndex): UE 5.6 SetLightMapIndex adds 0 channels,
	// whereas EnsureUVChannelsForLightmap adds 1 channel so LightmapUVIndex is addressable.
	const int32 BoundaryTargetIndex = MeshCopy->GetNumUVChannels(0);
	if (BoundaryTargetIndex < MAX_STATIC_TEXCOORDS)
	{
		const int32 AddedBoundary = FFluxPrimeVATBakeService::EnsureUVChannelsForLightmap(MeshCopy, 0, BoundaryTargetIndex);
		TestEqual(TEXT("Boundary index == current count adds exactly 1 channel"), AddedBoundary, 1);
		TestEqual(TEXT("Channel count reaches BoundaryTargetIndex + 1"),
			MeshCopy->GetNumUVChannels(0), BoundaryTargetIndex + 1);
	}

	return true;
}

#endif
