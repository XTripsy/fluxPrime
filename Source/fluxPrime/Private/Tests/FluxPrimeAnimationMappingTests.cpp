#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "NativeGameplayTags.h"
#include "UObject/UnrealType.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingWalk, "FluxPrime.Tests.AnimationMapping.Walk");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingAttack, "FluxPrime.Tests.AnimationMapping.Attack");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingMissing, "FluxPrime.Tests.AnimationMapping.Missing");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingNotify, "FluxPrime.Tests.AnimationMapping.Notify");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingId, "FluxPrime.Tests.AnimationMapping.Id");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingState, "FluxPrime.Tests.AnimationMapping.State");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingAnimState, "FluxPrime.Tests.AnimationMapping.AnimState");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingStart, "FluxPrime.Tests.AnimationMapping.Start");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingFrame, "FluxPrime.Tests.AnimationMapping.Frame");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingCell, "FluxPrime.Tests.AnimationMapping.Cell");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingTarget, "FluxPrime.Tests.AnimationMapping.Target");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingRequest, "FluxPrime.Tests.AnimationMapping.Request");

namespace
{
struct FAnimationMappingFixture
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;
	TArray<TObjectPtr<UFluxPrimeAnimationData>> Animations;
	FFluxPrimeAnimationSystem System;

	template<typename T>
	T& Property(UScriptStruct* Type, void* Object, const TCHAR* Name)
	{
		return *FindFProperty<FStructProperty>(Type, Name)->ContainerPtrToValuePtr<T>(Object);
	}

	void Add(FFluxPrimeDataConfig& Config, FGameplayTag Tag, UScriptStruct* Type)
	{
		Config.EntityDataTag = Tag;
		Config.ExpectedStructType = Type;
		Stores[0].AddBuffer(Tag, Type, Type->GetStructureSize(), 1);
	}

	FAnimationMappingFixture(bool MissingState, bool DuplicateNotify = false)
	{
		Stores.SetNum(1);
		Stores[0].SetTotalEntityCount(1);
		Stores[0].SetActiveEntityCount(1);

		auto& Config = Property<FAnimationSystemDataTagConfig>(System.StaticStruct(), &System, TEXT("DataTagConfig"));
		Add(Config.EntityDataIdConfig, TAG_AnimationMappingId, FFluxPrimeWrapperInt16::StaticStruct());
		Add(Config.EntityDataStateConfig, TAG_AnimationMappingState, FFluxPrimeWrapperInt8::StaticStruct());
		Add(Config.EntityDataAnimStateConfig, TAG_AnimationMappingAnimState, FFluxPrimeWrapperInt8::StaticStruct());
		Add(Config.EntityDataStartTimeAnimConfig, TAG_AnimationMappingStart, FFluxPrimeWrapperFloat::StaticStruct());
		Add(Config.EntityDataPreviousFrameAnimConfig, TAG_AnimationMappingFrame, FFluxPrimeWrapperFloat::StaticStruct());
		Add(Config.EntityDataCellIdConfig, TAG_AnimationMappingCell, FFluxPrimeWrapperInt32::StaticStruct());
		Add(Config.EntityDataTargetLocationConfig, TAG_AnimationMappingTarget, TBaseStructure<FVector>::Get());
		Add(Config.EntityDataRequestAnimationNotifyConfig, TAG_AnimationMappingRequest, FFluxPrimeWrapperInt32::StaticStruct());

		auto& Grid = Property<FFluxPrimeSpatialGridSystem>(System.StaticStruct(), &System, TEXT("SpatialGridSystem"));
		auto& GridConfig = Property<FSpatialGridSystemDataTagConfig>(Grid.StaticStruct(), &Grid, TEXT("DataTagConfig"));
		GridConfig.EntityDataLocationConfig.EntityDataTag = TAG_AnimationMappingTarget;
		GridConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		GridConfig.EntityDataCellIdConfig.EntityDataTag = TAG_AnimationMappingCell;
		GridConfig.EntityDataCellIdConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();

		Components.Add(NewObject<UInstancedStaticMeshComponent>());
		Components[0]->SetNumCustomDataFloats(6);
		Components[0]->AddInstance(FTransform::Identity);

		UFluxPrimeAnimationData* Animation = NewObject<UFluxPrimeAnimationData>();
		Animation->SampleRate = 30.0f;
		Animation->NumFrames = 31;
		Animation->Animations.SetNum(2);
		Animation->Animations[0].EndFrame = 10;
		Animation->Animations[1].StartFrame = 20;
		Animation->Animations[1].EndFrame = 30;
		Animation->DataAnimations.SetNum(2);

		FFluxPrimeAnimationDefinition& Walk = Animation->DataAnimations[0];
		Walk.StateTag = TAG_AnimationMappingWalk;
		auto& WalkClip = Walk.Variants.AddDefaulted_GetRef();
		WalkClip.AnimationEndFrame = 10;
		Walk.AnimationForceNotify = true;
		FFluxCrowdsAnimationNotify& WalkNotify = WalkClip.Notifies.AddDefaulted_GetRef();
		WalkNotify.AnimationNotifyTag = TAG_AnimationMappingNotify;
		WalkNotify.AnimationNotifyFrame = 5;
		if (DuplicateNotify)
		{
			FFluxCrowdsAnimationNotify& SecondNotify = WalkClip.Notifies.AddDefaulted_GetRef();
			SecondNotify.AnimationNotifyTag = TAG_AnimationMappingNotify;
			SecondNotify.AnimationNotifyFrame = 5;
		}

		FFluxPrimeAnimationDefinition& Attack = Animation->DataAnimations[1];
		Attack.StateTag = MissingState ? TAG_AnimationMappingMissing : TAG_AnimationMappingAttack;
		auto& AttackClip = Attack.Variants.AddDefaulted_GetRef();
		AttackClip.AnimationIndex = 1;
		AttackClip.AnimationStartFrame = 20;
		AttackClip.AnimationEndFrame = 30;
		Animations.Add(Animation);

		FFluxPrimeAnimationSystemsContext Context;
		Context.world = World;
		Context.componentsISMC = &Components;
		Context.resolvedAnimationData = &Animations;
		Context.dataStores = &Stores;
		Context.globalStateCount = 6;
		Context.getStateID = [](FGameplayTag Tag)
		{
			if (Tag == TAG_AnimationMappingWalk) return 2;
			if (Tag == TAG_AnimationMappingAttack) return 5;
			return static_cast<int32>(INDEX_NONE);
		};
		Context.getNotifyID = [](FGameplayTag) { return 42; };

		System.Initialized(Context);
	}

	~FAnimationMappingFixture()
	{
		World->DestroyWorld(false);
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationClipSelectionTest, "FluxPrime.High.AnimationClipSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationClipSelectionTest::RunTest(const FString& Parameters)
{
	using namespace FluxPrimeAnimationNotifyCompile;
	auto* Data = NewObject<UFluxPrimeAnimationData>();
	Data->SampleRate = 30.0f;
	Data->NumFrames = 101;
	Data->Animations.SetNum(2);
	Data->Animations[0].StartFrame = Data->Animations[0].EndFrame = 0;
	Data->Animations[1].StartFrame = 1;
	Data->Animations[1].EndFrame = 100;
	Data->DataAnimations.SetNum(2);
	auto& Walk = Data->DataAnimations[0];
	auto& Attack = Data->DataAnimations[1];
	Walk.StateTag = TAG_AnimationMappingWalk;
	Attack.StateTag = TAG_AnimationMappingAttack;
	Walk.Variants.SetNum(2);
	auto& LongClip = Walk.Variants[1];
	LongClip.AnimationIndex = 1;
	LongClip.AnimationStartFrame = 1;
	LongClip.AnimationEndFrame = 100;
	Attack.Variants.Add(LongClip);

	TArray<TObjectPtr<UFluxPrimeAnimationData>> Resolved;
	Resolved.Add(Data);
	FCompiledAnimationTable Compiled;
	const auto Recompile = [&]()
	{
		return Compile(Resolved, [](FGameplayTag Tag) { return Tag == TAG_AnimationMappingWalk ? 1 : 2; },
			FGetNotifyID(), 3, Compiled);
	};
	const auto Pick = [&](int32 State, uint32 Serial)
	{
		return SelectClip(Compiled, 12345u, 0, 6789u, State, Serial);
	};
	if (!TestTrue(TEXT("Single and equal weights compile"), Recompile().bSuccess)) return false;
	TestTrue(TEXT("Uniform choices have no sampler storage"), Compiled.FlatSamplers.IsEmpty());
	TestEqual(TEXT("Unauthored slot cannot select"), Pick(0, 0), INDEX_NONE);
	TestEqual(TEXT("Invalid state cannot select"), Pick(3, 0), INDEX_NONE);
	TestEqual(TEXT("Single clip returns its nonzero start"), Pick(2, 0), 2);
	TestEqual(TEXT("Single clip ignores all draw inputs"), SelectClip(Compiled, 0, 0, 0, 2, MAX_uint32), 2);

	constexpr int32 DrawCount = 16384;
	int32 ShortPicks = 0;
	bool bRepeated = false;
	int32 Previous = INDEX_NONE;
	for (int32 Serial = 0; Serial < DrawCount; ++Serial)
	{
		const int32 Clip = Pick(1, Serial);
		if (Clip != 0 && Clip != 1)
		{
			AddError(FString::Printf(TEXT("Equal draw %d escaped its state with index %d."), Serial, Clip));
			return false;
		}
		if (Clip == 0) ++ShortPicks;
		if (Clip == Previous) bRepeated = true;
		Previous = Clip;
	}
	TestTrue(TEXT("One and 100 frames have equal entry odds"), FMath::Abs(ShortPicks - DrawCount / 2) < DrawCount / 50);
	TestTrue(TEXT("Adjacent serials may repeat the same clip"), bRepeated);

	Walk.Variants[1].Weight = 3.0f;
	Attack.Variants.Add(Walk.Variants[0]);
	Attack.Variants.Add(LongClip);
	Attack.Variants[1].Weight = 2.0f;
	Attack.Variants[2].Weight = 5.0f;
	if (!TestTrue(TEXT("Two weighted slices compile"), Recompile().bSuccess)) return false;
	TestEqual(TEXT("One alias per weighted clip"), Compiled.FlatSamplers.Num(), 5);
	TestEqual(TEXT("First sampler starts at zero"), Compiled.Table.StateClipRanges[1].SamplerOffset, 0);
	TestEqual(TEXT("Second sampler follows the first"), Compiled.Table.StateClipRanges[2].SamplerOffset, 2);
	int32 Hits[3] = {};
	TArray<int32> Replay;
	Replay.Reserve(DrawCount);
	for (int32 Serial = 0; Serial < DrawCount; ++Serial)
	{
		const int32 Clip = Pick(2, Serial);
		if (Clip < 2 || Clip >= 5)
		{
			AddError(FString::Printf(TEXT("Weighted draw %d escaped its state with index %d."), Serial, Clip));
			return false;
		}
		++Hits[Clip - 2];
		Replay.Add(Clip);
	}
	TestTrue(TEXT("Weight one receives about one eighth"), FMath::Abs(Hits[0] - DrawCount / 8) < DrawCount / 50);
	TestTrue(TEXT("Weight two receives about two eighths"), FMath::Abs(Hits[1] - DrawCount / 4) < DrawCount / 50);
	TestTrue(TEXT("Weight five receives about five eighths"), FMath::Abs(Hits[2] - DrawCount * 5 / 8) < DrawCount / 50);
	// Reverse the durations without changing the weights, then replay the same entries in reverse order.
	Data->Animations[0].EndFrame = 99;
	Data->Animations[1].StartFrame = 100;
	for (auto& Definition : Data->DataAnimations)
	{
		for (auto& Variant : Definition.Variants)
		{
			const auto& Bake = Data->Animations[Variant.AnimationIndex];
			Variant.AnimationStartFrame = Bake.StartFrame;
			Variant.AnimationEndFrame = Bake.EndFrame;
		}
	}
	if (!TestTrue(TEXT("Weighted recompile succeeds"), Recompile().bSuccess)) return false;
	for (int32 Serial = DrawCount - 1; Serial >= 0; --Serial)
	{
		if (Pick(2, Serial) != Replay[Serial])
		{
			AddError(FString::Printf(TEXT("Entry %d changed with duration or call order."), Serial));
			return false;
		}
	}

	const float InvalidWeights[] = {
		0.0f, -1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()
	};
	for (float Weight : InvalidWeights)
	{
		Attack.Variants[1].Weight = Weight;
		const auto Result = Recompile();
		TestFalse(TEXT("Invalid weight fails compilation"), Result.bSuccess);
		TestTrue(TEXT("Weight error identifies the variant"), !Result.Errors.IsEmpty()
			&& Result.Errors[0].Field == TEXT("DataAnimations[1].Variants[1].Weight"));
		TestTrue(TEXT("Failed compile clears clips and samplers"), Compiled.Table.FlatClips.IsEmpty()
			&& Compiled.FlatSamplers.IsEmpty());
		TestEqual(TEXT("No stale selection"), Pick(2, 0), INDEX_NONE);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationPauseClockTest, "FluxPrime.Pause.AnimationClock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationPauseClockTest::RunTest(const FString& Parameters)
{
	FAnimationMappingFixture Fixture(false);
	auto* State = reinterpret_cast<FFluxPrimeWrapperInt8*>(Fixture.Stores[0].GetRawBufferData(Fixture.Stores[0].GetDataID(TAG_AnimationMappingState)));
	auto* AnimState = reinterpret_cast<FFluxPrimeWrapperInt8*>(Fixture.Stores[0].GetRawBufferData(Fixture.Stores[0].GetDataID(TAG_AnimationMappingAnimState)));
	State[0].ValueInt8 = 2;
	AnimState[0].ValueInt8 = 5;
	Fixture.World->TimeSeconds = 2.0f;
	Fixture.World->RealTimeSeconds = 12.0f;
	Fixture.System.ExecuteSystem(0.1f, Fixture.Stores);
	TestEqual(TEXT("VAT clip starts in world game-time domain"), Fixture.Components[0]->PerInstanceSMCustomData[3], 2.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationNotifyTriggerTest, "FluxPrime.High.AnimationNotifyTrigger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationNotifyTriggerTest::RunTest(const FString& Parameters)
{
	FAnimationMappingFixture Fixture(false);
	auto* State = reinterpret_cast<FFluxPrimeWrapperInt8*>(Fixture.Stores[0].GetRawBufferData(Fixture.Stores[0].GetDataID(TAG_AnimationMappingState)));
	auto* AnimState = reinterpret_cast<FFluxPrimeWrapperInt8*>(Fixture.Stores[0].GetRawBufferData(Fixture.Stores[0].GetDataID(TAG_AnimationMappingAnimState)));
	auto* Start = reinterpret_cast<FFluxPrimeWrapperFloat*>(Fixture.Stores[0].GetRawBufferData(Fixture.Stores[0].GetDataID(TAG_AnimationMappingStart)));
	auto* Request = reinterpret_cast<FFluxPrimeWrapperInt32*>(Fixture.Stores[0].GetRawBufferData(Fixture.Stores[0].GetDataID(TAG_AnimationMappingRequest)));

	State[0].ValueInt8 = 2;
	AnimState[0].ValueInt8 = 2;
	Start[0].ValueFloat = 0.0f;
	Request[0].ValueInt32 = INDEX_NONE;
	Fixture.World->TimeSeconds = 5.0f / 30.0f;

	Fixture.System.ExecuteSystem(0.1f, Fixture.Stores);
	TestEqual(TEXT("Notify fires on its authored frame"), Request[0].ValueInt32, 42);
	TestEqual(TEXT("A single notify is not an overlap"), Fixture.System.GetNotifyOverlapCount(), int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationNotifyOverlapTest, "FluxPrime.High.AnimationNotifyOverlap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationNotifyOverlapTest::RunTest(const FString& Parameters)
{
	FAnimationMappingFixture Fixture(false, true);
	auto* State = reinterpret_cast<FFluxPrimeWrapperInt8*>(Fixture.Stores[0].GetRawBufferData(Fixture.Stores[0].GetDataID(TAG_AnimationMappingState)));
	auto* AnimState = reinterpret_cast<FFluxPrimeWrapperInt8*>(Fixture.Stores[0].GetRawBufferData(Fixture.Stores[0].GetDataID(TAG_AnimationMappingAnimState)));
	auto* Start = reinterpret_cast<FFluxPrimeWrapperFloat*>(Fixture.Stores[0].GetRawBufferData(Fixture.Stores[0].GetDataID(TAG_AnimationMappingStart)));

	State[0].ValueInt8 = 2;
	AnimState[0].ValueInt8 = 2;
	Start[0].ValueFloat = 0.0f;
	Fixture.World->TimeSeconds = 5.0f / 30.0f;

	Fixture.System.ExecuteSystem(0.1f, Fixture.Stores);
	TestEqual(TEXT("Two notifies on one tick are counted"), Fixture.System.GetNotifyOverlapCount(), int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationMappingTest, "FluxPrime.High.AnimationMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationMappingTest::RunTest(const FString& Parameters)
{
	UObject* outer = GetTransientPackage();

	FFluxPrimeAnimationSystem system;
	TArray<TObjectPtr<UFluxPrimeAnimationData>> resolved;

	AddExpectedError(TEXT("Expected 1 to 128 animation archetypes"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Empty catalog cannot resolve a mapping"), system.InitializeAnimationMapping(resolved, 4));

	resolved.Add(nullptr);
	AddExpectedError(TEXT("no animation asset is resolved"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("A missing archetype asset aborts mapping"), system.InitializeAnimationMapping(resolved, 4));

	resolved.Reset();
	resolved.Add(NewObject<UFluxPrimeAnimationData>(outer));
	resolved[0]->NumFrames = 1;
	resolved[0]->Animations.SetNum(1);
	TestTrue(TEXT("A fully resolved archetype set builds a mapping"), system.InitializeAnimationMapping(resolved, 4));
	TestEqual(TEXT("Animation arrays are sized by the global state count"),
		system.GetRuntimeAnimationMapping()[0].AnimationStart.Num(), 4);

	{
		FAnimationMappingFixture Fixture(false);
		TestTrue(TEXT("Sparse global state ids initialize"), Fixture.System.IsAllDataValid);
		const auto& Mapping = Fixture.System.GetRuntimeAnimationMapping()[0];
		TestEqual(TEXT("Mapping is sized to the global state table"), Mapping.AnimationStart.Num(), 6);
		TestEqual(TEXT("Walk resolves to its global id start"), Mapping.AnimationStart[2], 0u);
		TestEqual(TEXT("Walk resolves to its global id end"), Mapping.AnimationEnd[2], 10u);
		TestTrue(TEXT("Walk resolves to its global id notify flag"), Mapping.AnimationForceNotify[2]);
		TestEqual(TEXT("Attack resolves to its global id start"), Mapping.AnimationStart[5], 20u);
		TestEqual(TEXT("Attack resolves to its global id end"), Mapping.AnimationEnd[5], 30u);
		TestEqual(TEXT("Unused global id stays a safe hole"), Mapping.AnimationStart[0], 0u);
		TestEqual(TEXT("Unused global id stays a safe hole end"), Mapping.AnimationEnd[0], 0u);
		TestFalse(TEXT("Unused global id 0 is not an authored animation"), Mapping.AnimationStateValid[0]);
		TestFalse(TEXT("Unused global id 1 is a hole"), Mapping.AnimationStateValid[1]);
		TestTrue(TEXT("Walk marks its global id valid"), Mapping.AnimationStateValid[2]);
		TestFalse(TEXT("Unused global id 3 is a hole"), Mapping.AnimationStateValid[3]);
		TestFalse(TEXT("Unused global id 4 is a hole"), Mapping.AnimationStateValid[4]);
		TestTrue(TEXT("Attack marks its global id valid"), Mapping.AnimationStateValid[5]);

		const auto& Table = Fixture.System.GetRuntimeNotifyTable();
		TestEqual(TEXT("The compiled attack uses the second bake"), Table.FlatClips[Table.StateClipRanges[5].Start].VATIndex, 1);
		TestEqual(TEXT("Walk has a single compatibility slice"), Table.GetRange(0, 2).Count, 1);
		auto& Variants = Fixture.Animations[0]->DataAnimations[1].Variants;
		const auto AttackCopy = Variants[0];
		Variants.Add(AttackCopy);
		AddExpectedError(TEXT("requires variant playback"), EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("Multi-clip playback stays gated"), Fixture.System.InitializeAnimationMapping(Fixture.Animations, 6));
		TestTrue(TEXT("No partial compatibility mapping"), Fixture.System.GetRuntimeAnimationMapping().IsEmpty());
		TestTrue(TEXT("No stale playback clips"), Table.FlatClips.IsEmpty());
		Variants.SetNum(1);
		TestTrue(TEXT("Single clip reinitializes"), Fixture.System.InitializeAnimationMapping(Fixture.Animations, 6));
		Fixture.Animations[0]->SampleRate = 24.0f;
		AddExpectedError(TEXT("differs from SourceFrameRate"), EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("Sample rate mismatch fails"), Fixture.System.InitializeAnimationMapping(Fixture.Animations, 6));
		TestTrue(TEXT("Failed rate check clears notifies"), Table.FlatNotifies.IsEmpty());
		Fixture.Animations[0]->SampleRate = 30.0f;
		TestTrue(TEXT("Corrected rate reinitializes"), Fixture.System.InitializeAnimationMapping(Fixture.Animations, 6));
		Variants.Reset();
		AddExpectedError(TEXT("DataAnimations[1].Variants"), EAutomationExpectedErrorFlags::Contains, 1, /* IsRegex */ false);
		TestFalse(TEXT("Empty state cannot revive legacy frames"), Fixture.System.InitializeAnimationMapping(Fixture.Animations, 6));
		TestTrue(TEXT("Failed compile clears mapping"), Fixture.System.GetRuntimeAnimationMapping().IsEmpty());
		TestTrue(TEXT("Failed compile clears table"), Table.StateClipRanges.IsEmpty());
	}

	{
		AddExpectedError(TEXT("is not registered"), EAutomationExpectedErrorFlags::Contains, 1);
		FAnimationMappingFixture Fixture(true);
		TestFalse(TEXT("An unregistered state tag invalidates the animation system"), Fixture.System.IsAllDataValid);
	}

	{
		FFluxPrimeAnimationSystem LimitSystem;
		TArray<TObjectPtr<UFluxPrimeAnimationData>> LimitResolved;
		LimitResolved.Add(NewObject<UFluxPrimeAnimationData>(outer));
		AddExpectedError(TEXT("exceeds the int8 runtime carrier limit"), EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("A global table above the int8 limit is rejected"),
			LimitSystem.InitializeAnimationMapping(LimitResolved, FluxPrimeMaxGlobalStateCount + 1));
	}

	return true;
}
#endif
