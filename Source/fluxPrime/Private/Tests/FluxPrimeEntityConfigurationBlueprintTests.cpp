// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Framework/Capabilities/FluxPrimeBlueprintCapabilities.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Libraries/FluxPrimePreviewLibrary.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "NativeGameplayTags.h"

namespace
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_FluxPrimeBPTestIdle, "FluxPrime.Test.BP.State.Idle");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_FluxPrimeBPTestNotifyStep, "FluxPrime.Test.BP.Notify.Step");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_FluxPrimePreviewTestWalk, "FluxPrime.Test.Preview.State.Walk");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_FluxPrimePreviewTestMissing, "FluxPrime.Test.Preview.State.Missing");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_FluxPrimePreviewTestBadRange, "FluxPrime.Test.Preview.State.BadRange");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_FluxPrimePreviewTestAttack, "FluxPrime.Test.Preview.State.Attack");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_FluxPrimePreviewTestNotFound, "FluxPrime.Test.Preview.State.NotFound");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEntityConfigurationBlueprintTest,
	"FluxPrime.Framework.EntityConfigBlueprint.AllSixFunctionsAndRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeEntityConfigurationBlueprintTest::RunTest(const FString& Parameters)
{
	const UClass* BaseClass = UFluxPrimeBaseEntityConfiguration::StaticClass();
	const TCHAR* ExpectedFunctions[] = {
		TEXT("GetDomainName"),
		TEXT("GetConfigurationReferencesBP"),
		TEXT("SetConfigurationReferenceBP"),
		TEXT("GetGlobalTagsBP"),
		TEXT("ValidateConfigurationBP"),
		TEXT("GetConfigurationFactsBP")
	};
	for (const TCHAR* FunctionName : ExpectedFunctions)
	{
		const UFunction* Function = BaseClass->FindFunctionByName(FName(FunctionName));
		if (TestNotNull(*FString::Printf(TEXT("Base exposes UFUNCTION %s"), FunctionName), Function))
		{
			TestTrue(*FString::Printf(TEXT("%s is BlueprintCallable"), FunctionName),
				Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}
	}

	UFluxPrimeEntityConfiguration* EntityConfig = NewObject<UFluxPrimeEntityConfiguration>(GetTransientPackage());
	UFluxPrimeBaseEntityConfiguration* BaseConfig = EntityConfig;
	UFluxPrimeStateConfiguration* StateConfig = NewObject<UFluxPrimeStateConfiguration>(GetTransientPackage());
	UFluxPrimeAnimationData* AnimData = NewObject<UFluxPrimeAnimationData>(GetTransientPackage());
	UStaticMesh* MeshAsset = NewObject<UStaticMesh>(GetTransientPackage());

	const FGameplayTag IdleTag = TAG_FluxPrimeBPTestIdle.GetTag();
	const FGameplayTag NotifyTag = TAG_FluxPrimeBPTestNotifyStep.GetTag();

	FFluxPrimeStateDataEditor StateEntry;
	StateEntry.IdentityState = IdleTag;
	StateConfig->StateData.Add(StateEntry);

	FFluxPrimeAnimationDefinition AnimDef;
	AnimDef.StateTag = IdleTag;
	AnimDef.AnimationStartFrame = 10;
	AnimDef.AnimationEndFrame = 40;
	FFluxPrimeAnimationNotify Notify;
	Notify.AnimationNotifyTag = NotifyTag;
	Notify.AnimationNotifyFrame = 20;
	AnimDef.Notifies.Add(Notify);
	AnimData->DataAnimations.Add(AnimDef);

	// 1. GetDomainName
	TestEqual(TEXT("Neutral config reports NAME_None domain"), BaseConfig->GetDomainName(), NAME_None);

	// Empty state before references are assigned
	const FFluxPrimeBPGlobalTagSnapshot EmptyTags = BaseConfig->GetGlobalTagsBP();
	TestEqual(TEXT("Empty config has no state tags"), EmptyTags.StateTags.Num(), 0);
	TestEqual(TEXT("Empty config has no notify tags"), EmptyTags.NotifyTags.Num(), 0);

	// 2 & 3. SetConfigurationReferenceBP + GetConfigurationReferencesBP round-trip
	FString Error;
	TestFalse(TEXT("Unknown slot fails"), BaseConfig->SetConfigurationReferenceBP(FName(TEXT("InvalidSlot")), MeshAsset, Error));
	TestFalse(TEXT("Unknown slot reports error"), Error.IsEmpty());

	TestFalse(TEXT("Wrong asset type fails on Mesh slot"), BaseConfig->SetConfigurationReferenceBP(FName(TEXT("Mesh")), StateConfig, Error));
	TestFalse(TEXT("Wrong asset type reports error"), Error.IsEmpty());

	TestTrue(TEXT("Mesh slot accepts StaticMesh"), BaseConfig->SetConfigurationReferenceBP(FName(TEXT("Mesh")), MeshAsset, Error));
	TestTrue(TEXT("Mesh slot assignment clears error"), Error.IsEmpty());

	TestTrue(TEXT("State slot accepts StateConfiguration"), BaseConfig->SetConfigurationReferenceBP(FName(TEXT("State")), StateConfig, Error));
	TestTrue(TEXT("Animation slot accepts AnimationData"), BaseConfig->SetConfigurationReferenceBP(FName(TEXT("Animation")), AnimData, Error));

	const TArray<FFluxPrimeBPConfigReference> Refs = BaseConfig->GetConfigurationReferencesBP();
	TestEqual(TEXT("Mesh, State, and Animation slots reported"), Refs.Num(), 3);
	TestEqual(TEXT("Mesh slot path round-trips"), Refs[0].Asset, FSoftObjectPath(MeshAsset));
	TestEqual(TEXT("State slot path round-trips"), Refs[1].Asset, FSoftObjectPath(StateConfig));
	TestEqual(TEXT("Animation slot path round-trips"), Refs[2].Asset, FSoftObjectPath(AnimData));

	// 4. GetGlobalTagsBP
	const FFluxPrimeBPGlobalTagSnapshot Tags = BaseConfig->GetGlobalTagsBP();
	TestEqual(TEXT("State tag count"), Tags.StateTags.Num(), 1);
	if (Tags.StateTags.Num() == 1)
	{
		TestEqual(TEXT("State tag preserved"), Tags.StateTags[0], IdleTag);
	}
	TestEqual(TEXT("Notify tag count"), Tags.NotifyTags.Num(), 1);
	if (Tags.NotifyTags.Num() == 1)
	{
		TestEqual(TEXT("Notify tag preserved"), Tags.NotifyTags[0], NotifyTag);
	}

	// 5. ValidateConfigurationBP (clears stale diagnostics and returns true on no errors)
	FFluxPrimeBPConfigurationView View;
	View.Domain = NAME_None;
	View.Role = EFluxPrimeBPConfigRole::Server;
	TArray<FFluxPrimeBPConfigDiagnostic> Diagnostics;
	FFluxPrimeBPConfigDiagnostic StaleDiagnostic;
	StaleDiagnostic.Code = FName(TEXT("Stale"));
	Diagnostics.Add(StaleDiagnostic);
	TestTrue(TEXT("ValidateConfigurationBP succeeds with zero errors"),
		BaseConfig->ValidateConfigurationBP(View, EFluxPrimeBPValidationPass::Draft, Diagnostics));
	TestEqual(TEXT("ValidateConfigurationBP resets output diagnostics"), Diagnostics.Num(), 0);

	// 6. GetConfigurationFactsBP
	const FFluxPrimeBPEntityFacts Facts = BaseConfig->GetConfigurationFactsBP();
	TestEqual(TEXT("Neutral entity requests no ability tags"), Facts.RequestedAbilityTags.Num(), 0);
	TestEqual(TEXT("Neutral entity requires no extra capabilities"), Facts.RequiredCapabilities.Num(), 0);

	// Clear slot cleanly with nullptr
	TestTrue(TEXT("Clearing Mesh slot with nullptr succeeds"), BaseConfig->SetConfigurationReferenceBP(FName(TEXT("Mesh")), nullptr, Error));
	TestTrue(TEXT("Mesh reference is cleared"), EntityConfig->Mesh.IsNull());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePreviewLibraryLookupTest,
	"FluxPrime.Framework.PreviewLibrary.AssetResolutionAndFrameLookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimePreviewLibraryLookupTest::RunTest(const FString& Parameters)
{
	// Null guards
	TestNull(TEXT("GetPreviewMesh handles nullptr"), UFluxPrimePreviewLibrary::GetPreviewMesh(nullptr));
	TestNull(TEXT("GetPreviewAnimationData handles nullptr"), UFluxPrimePreviewLibrary::GetPreviewAnimationData(nullptr));

	UFluxPrimeEntityConfiguration* EntityConfig = NewObject<UFluxPrimeEntityConfiguration>(GetTransientPackage());
	UStaticMesh* MeshAsset = NewObject<UStaticMesh>(GetTransientPackage());
	UFluxPrimeAnimationData* AnimData = NewObject<UFluxPrimeAnimationData>(GetTransientPackage());
	EntityConfig->Mesh = MeshAsset;
	EntityConfig->AnimationData = AnimData;

	TestEqual(TEXT("GetPreviewMesh resolves via base pointer"),
		UFluxPrimePreviewLibrary::GetPreviewMesh(EntityConfig), MeshAsset);
	TestEqual(TEXT("GetPreviewAnimationData resolves via base pointer"),
		UFluxPrimePreviewLibrary::GetPreviewAnimationData(EntityConfig), AnimData);

	const FGameplayTag WalkTag = TAG_FluxPrimePreviewTestWalk.GetTag();
	const FGameplayTag MissingTag = TAG_FluxPrimePreviewTestMissing.GetTag();
	const FGameplayTag BadRangeTag = TAG_FluxPrimePreviewTestBadRange.GetTag();

	FFluxPrimeAnimationDefinition WalkDef;
	WalkDef.StateTag = WalkTag;
	WalkDef.AnimationStartFrame = 12;
	WalkDef.AnimationEndFrame = 48;
	AnimData->DataAnimations.Add(WalkDef);

	FFluxPrimeAnimationDefinition BadDef;
	BadDef.StateTag = BadRangeTag;
	BadDef.AnimationStartFrame = 50;
	BadDef.AnimationEndFrame = 20;
	AnimData->DataAnimations.Add(BadDef);

	float StartFrame = 99.0f;
	float EndFrame = 99.0f;
	FGameplayTag FoundTag;

	TestFalse(TEXT("Lookup by state rejects null AnimationData"),
		UFluxPrimePreviewLibrary::GetPreviewAnimationFrameRangeByState(nullptr, WalkTag, StartFrame, EndFrame));
	TestEqual(TEXT("Null lookup resets StartFrame"), StartFrame, 0.0f);
	TestEqual(TEXT("Null lookup resets EndFrame"), EndFrame, 0.0f);

	TestFalse(TEXT("Lookup by state rejects invalid tag"),
		UFluxPrimePreviewLibrary::GetPreviewAnimationFrameRangeByState(AnimData, FGameplayTag(), StartFrame, EndFrame));
	TestFalse(TEXT("Lookup by state rejects missing tag"),
		UFluxPrimePreviewLibrary::GetPreviewAnimationFrameRangeByState(AnimData, MissingTag, StartFrame, EndFrame));
	TestFalse(TEXT("Lookup by state rejects inverted frame range"),
		UFluxPrimePreviewLibrary::GetPreviewAnimationFrameRangeByState(AnimData, BadRangeTag, StartFrame, EndFrame));

	TestTrue(TEXT("Lookup by state finds WalkTag"),
		UFluxPrimePreviewLibrary::GetPreviewAnimationFrameRangeByState(AnimData, WalkTag, StartFrame, EndFrame));
	TestEqual(TEXT("Walk StartFrame"), StartFrame, 12.0f);
	TestEqual(TEXT("Walk EndFrame"), EndFrame, 48.0f);

	TestFalse(TEXT("Lookup by index rejects negative index"),
		UFluxPrimePreviewLibrary::GetPreviewAnimationFrameRangeByIndex(AnimData, -1, StartFrame, EndFrame, FoundTag));
	TestFalse(TEXT("Lookup by index rejects out-of-range index"),
		UFluxPrimePreviewLibrary::GetPreviewAnimationFrameRangeByIndex(AnimData, 2, StartFrame, EndFrame, FoundTag));
	TestFalse(TEXT("Lookup by index rejects inverted frame range"),
		UFluxPrimePreviewLibrary::GetPreviewAnimationFrameRangeByIndex(AnimData, 1, StartFrame, EndFrame, FoundTag));

	TestTrue(TEXT("Lookup by index finds index 0"),
		UFluxPrimePreviewLibrary::GetPreviewAnimationFrameRangeByIndex(AnimData, 0, StartFrame, EndFrame, FoundTag));
	TestEqual(TEXT("Index 0 StartFrame"), StartFrame, 12.0f);
	TestEqual(TEXT("Index 0 EndFrame"), EndFrame, 48.0f);
	TestEqual(TEXT("Index 0 StateTag"), FoundTag, WalkTag);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePreviewLibraryCustomDataTest,
	"FluxPrime.Framework.PreviewLibrary.CustomDataParityAndGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimePreviewLibraryCustomDataTest::RunTest(const FString& Parameters)
{
	// Null ISMC guard
	TestFalse(TEXT("Null ISMC rejected"),
		UFluxPrimePreviewLibrary::ApplyPreviewAnimationCustomData(nullptr, 0, 0.0f, 10.0f, 1.0f));

	UInstancedStaticMeshComponent* ISMC = NewObject<UInstancedStaticMeshComponent>(GetTransientPackage());
	// Empty ISMC guard
	TestFalse(TEXT("Empty ISMC rejects index 0"),
		UFluxPrimePreviewLibrary::ApplyPreviewAnimationCustomData(ISMC, 0, 0.0f, 10.0f, 1.0f));

	// Insufficient NumCustomDataFloats guard
	ISMC->SetNumCustomDataFloats(4);
	ISMC->AddInstance(FTransform::Identity, false);
	TestFalse(TEXT("NumCustomDataFloats < 6 rejected"),
		UFluxPrimePreviewLibrary::ApplyPreviewAnimationCustomData(ISMC, 0, 0.0f, 10.0f, 1.0f));

	// Valid stride matching FFluxPrimeAnimationSystem::AnimationCustomDataFloatCount (6)
	ISMC->SetNumCustomDataFloats(FFluxPrimeAnimationSystem::AnimationCustomDataFloatCount);
	ISMC->AddInstance(FTransform::Identity, false);

	// Out-of-bounds instance index guards
	TestFalse(TEXT("Negative instance index rejected"),
		UFluxPrimePreviewLibrary::ApplyPreviewAnimationCustomData(ISMC, -1, 0.0f, 10.0f, 1.0f));
	TestFalse(TEXT("Instance index >= count rejected"),
		UFluxPrimePreviewLibrary::ApplyPreviewAnimationCustomData(ISMC, 2, 0.0f, 10.0f, 1.0f));

	// Exact index 0..5 parity with FFluxPrimeAnimationSystem::SwitchAnimation:
	// [0]=PreviousStartTime, [1]=PreviousStartFrame, [2]=PreviousEndFrame,
	// [3]=RealTime, [4]=StartFrame, [5]=EndFrame
	TestTrue(TEXT("Valid write to instance 1 succeeds"),
		UFluxPrimePreviewLibrary::ApplyPreviewAnimationCustomData(
			ISMC, 1, 15.0f, 45.0f, 3.25f, 1.5f, 2.0f, 10.0f, false));

	const int32 BaseOffset = 1 * FFluxPrimeAnimationSystem::AnimationCustomDataFloatCount;
	if (TestTrue(TEXT("Custom data buffer has instance 1 floats"),
		ISMC->PerInstanceSMCustomData.Num() >= BaseOffset + 6))
	{
		TestEqual(TEXT("Index 0 == PreviousStartTime"), ISMC->PerInstanceSMCustomData[BaseOffset + 0], 1.5f);
		TestEqual(TEXT("Index 1 == PreviousStartFrame"), ISMC->PerInstanceSMCustomData[BaseOffset + 1], 2.0f);
		TestEqual(TEXT("Index 2 == PreviousEndFrame"), ISMC->PerInstanceSMCustomData[BaseOffset + 2], 10.0f);
		TestEqual(TEXT("Index 3 == RealTime"), ISMC->PerInstanceSMCustomData[BaseOffset + 3], 3.25f);
		TestEqual(TEXT("Index 4 == StartFrame"), ISMC->PerInstanceSMCustomData[BaseOffset + 4], 15.0f);
		TestEqual(TEXT("Index 5 == EndFrame"), ISMC->PerInstanceSMCustomData[BaseOffset + 5], 45.0f);
	}

	// Convenience helper ApplyPreviewStateCustomData
	UFluxPrimeAnimationData* AnimData = NewObject<UFluxPrimeAnimationData>(GetTransientPackage());
	const FGameplayTag AttackTag = TAG_FluxPrimePreviewTestAttack.GetTag();
	const FGameplayTag MissingTag = TAG_FluxPrimePreviewTestNotFound.GetTag();
	FFluxPrimeAnimationDefinition AttackDef;
	AttackDef.StateTag = AttackTag;
	AttackDef.AnimationStartFrame = 60;
	AttackDef.AnimationEndFrame = 90;
	AnimData->DataAnimations.Add(AttackDef);

	TestTrue(TEXT("ApplyPreviewStateCustomData succeeds for valid state"),
		UFluxPrimePreviewLibrary::ApplyPreviewStateCustomData(ISMC, 0, AnimData, AttackTag, 7.5f, 0.0f, -1.0f, -1.0f, false));
	TestEqual(TEXT("State helper [0] == PreviousStartTime"), ISMC->PerInstanceSMCustomData[0], 0.0f);
	TestEqual(TEXT("State helper [1] == PreviousStartFrame"), ISMC->PerInstanceSMCustomData[1], -1.0f);
	TestEqual(TEXT("State helper [2] == PreviousEndFrame"), ISMC->PerInstanceSMCustomData[2], -1.0f);
	TestEqual(TEXT("State helper [3] == RealTime"), ISMC->PerInstanceSMCustomData[3], 7.5f);
	TestEqual(TEXT("State helper [4] == StartFrame"), ISMC->PerInstanceSMCustomData[4], 60.0f);
	TestEqual(TEXT("State helper [5] == EndFrame"), ISMC->PerInstanceSMCustomData[5], 90.0f);

	TestFalse(TEXT("ApplyPreviewStateCustomData fails safely for missing state"),
		UFluxPrimePreviewLibrary::ApplyPreviewStateCustomData(ISMC, 0, AnimData, MissingTag, 9.0f, 0.0f, -1.0f, -1.0f, false));
	TestEqual(TEXT("Failed state lookup leaves prior custom data untouched"), ISMC->PerInstanceSMCustomData[3], 7.5f);

	return true;
}

#endif
