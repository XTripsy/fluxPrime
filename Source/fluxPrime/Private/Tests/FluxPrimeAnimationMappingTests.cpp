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
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingHead, "FluxPrime.Tests.AnimationMapping.Head");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingLocation, "FluxPrime.Tests.AnimationMapping.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingId, "FluxPrime.Tests.AnimationMapping.Id");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingState, "FluxPrime.Tests.AnimationMapping.State");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingAnimState, "FluxPrime.Tests.AnimationMapping.AnimState");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingStart, "FluxPrime.Tests.AnimationMapping.Start");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingFrame, "FluxPrime.Tests.AnimationMapping.Frame");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingCell, "FluxPrime.Tests.AnimationMapping.Cell");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingTarget, "FluxPrime.Tests.AnimationMapping.Target");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingRequest, "FluxPrime.Tests.AnimationMapping.Request");

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingClip, "FluxPrime.Tests.AnimationMapping.Clip");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingSerial, "FluxPrime.Tests.AnimationMapping.Serial");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingCycle, "FluxPrime.Tests.AnimationMapping.Cycle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingPending, "FluxPrime.Tests.AnimationMapping.Pending");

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

	template<typename TConfig>
	void Add(TConfig& Config, FGameplayTag Tag, UScriptStruct* Type)
	{
		Config.EntityDataTag = Tag;
		Config.ExpectedStructType = Type;
		Stores[0].AddBuffer(Tag, Type, Type->GetStructureSize(), 1);
	}

	FFluxPrimeAnimationSystemsContext Context;

	template<typename T>
	T& Row(FGameplayTag Tag)
	{
		return *reinterpret_cast<T*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(Tag)));
	}

	void Tick(float Seconds)
	{
		World->TimeSeconds = Seconds;
		System.ExecuteSystem(0.f, Stores);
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
		Add(GridConfig.EntityDataLocationConfig, TAG_AnimationMappingLocation, TBaseStructure<FVector>::Get());
		GridConfig.EntityDataCellIdConfig.EntityDataTag = TAG_AnimationMappingCell;
		GridConfig.EntityDataCellIdConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();

		Components.Add(NewObject<UInstancedStaticMeshComponent>());
		Components[0]->SetNumCustomDataFloats(FluxPrimeCustomDataLayout::TotalCustomDataFloatCount);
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
		Context.getNotifyID = [](FGameplayTag Tag) { return Tag == TAG_AnimationMappingHead ? 43 : 42; };

		System.Initialized(Context);
	}

	void AddWeightedAttack()
	{
		auto& Config = Property<FAnimationSystemDataTagConfig>(System.StaticStruct(), &System, TEXT("DataTagConfig"));
		auto& Rows = Config.PlaybackRows.AddDefaulted_GetRef();
		Add(Rows.ActiveClipIndex, TAG_AnimationMappingClip, FFluxPrimeWrapperInt32::StaticStruct());
		Add(Rows.RestartSerial, TAG_AnimationMappingSerial, FFluxPrimeWrapperUint32::StaticStruct());
		Add(Rows.Cycle, TAG_AnimationMappingCycle, FFluxPrimeWrapperUint32::StaticStruct());
		Add(Rows.PendingSample, TAG_AnimationMappingPending, FFluxPrimePendingAnimationSample::StaticStruct());
		Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingClip).ValueInt32 = INDEX_NONE;
		auto& Bake = Animations[0]->Animations.AddDefaulted_GetRef();
		Bake.StartFrame = 11;
		Bake.EndFrame = 19;
		auto& Variant = Animations[0]->DataAnimations[1].Variants.AddDefaulted_GetRef();
		Variant.AnimationIndex = 2;
		Variant.AnimationStartFrame = Bake.StartFrame;
		Variant.AnimationEndFrame = Bake.EndFrame;
		Variant.Weight = 3.f;
	}

	void AddCosmeticLoops()
	{
		AddWeightedAttack();
		auto& Attack = Animations[0]->DataAnimations[1];
		Attack.bRerollOnLoop = true;
		Attack.Variants[1].Weight = 1.f;
		for (auto& Variant : Attack.Variants)
		{
			auto& Tail = Variant.Notifies.AddDefaulted_GetRef();
			Tail.AnimationNotifyTag = TAG_AnimationMappingNotify;
			Tail.AnimationNotifyFrame = Variant.AnimationEndFrame;
			auto& Head = Variant.Notifies.AddDefaulted_GetRef();
			Head.AnimationNotifyTag = TAG_AnimationMappingHead;
			Head.AnimationNotifyFrame = Variant.AnimationStartFrame;
		}
		FFluxPrimeTagFact Fact;
		Fact.Role = EFluxPrimeConfigRole::Any;
		Fact.Tag = TAG_AnimationMappingNotify;
		Context.notifyFacts.CosmeticNotifyTags.Add(Fact);
		Fact.Tag = TAG_AnimationMappingHead;
		Context.notifyFacts.CosmeticNotifyTags.Add(Fact);
		Row<FFluxPrimeWrapperInt8>(TAG_AnimationMappingState).ValueInt8 = 5;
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationSelectionParityTest, "FluxPrime.High.AnimationSelectionParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationSelectionParityTest::RunTest(const FString& Parameters)
{
	using namespace FluxPrimeAnimationNotifyCompile;
	for (float Weight : { 1.f, 3.f })
	{
		FAnimationMappingFixture F(false);
		F.AddWeightedAttack();
		F.Context.sessionSeed = 12345u;
		auto& Attack = F.Animations[0]->DataAnimations[1];
		Attack.AnimationForceNotify = true;
		// Shared bake and trigger frame make the selected slice the only way to distinguish the events.
		Attack.Variants[1] = Attack.Variants[0];
		Attack.Variants[1].Weight = Weight;
		for (int32 Ordinal = 0; Ordinal < 2; ++Ordinal)
		{
			auto& Event = Attack.Variants[Ordinal].Notifies.AddDefaulted_GetRef();
			Event.AnimationNotifyTag = Ordinal == 0 ? TAG_AnimationMappingNotify : TAG_AnimationMappingHead;
			Event.AnimationNotifyFrame = 23;
			auto& Fact = F.Context.notifyFacts.CosmeticNotifyTags.AddDefaulted_GetRef();
			Fact.Tag = Event.AnimationNotifyTag;
			Fact.Role = EFluxPrimeConfigRole::Any;
		}

		FCompiledAnimationTable Reference;
		if (!TestTrue(TEXT("Reference selection compiles"), Compile(F.Animations, F.Context.getStateID,
			F.Context.getNotifyID, F.Context.globalStateCount, Reference).bSuccess)) return false;
		F.System.Initialized(F.Context);
		if (!TestTrue(TEXT("Shared bake initializes"), F.System.IsAllDataValid)) return false;
		F.Row<FFluxPrimeWrapperInt16>(TAG_AnimationMappingId).ValueInt16 = 0;
		F.Row<FFluxPrimeWrapperInt8>(TAG_AnimationMappingState).ValueInt8 = 5;
		const auto& Clip = F.Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingClip).ValueInt32;
		const auto& Restart = F.Row<FFluxPrimeWrapperUint32>(TAG_AnimationMappingSerial).ValueUint32;
		auto& Cursor = F.Row<FFluxPrimeWrapperFloat>(TAG_AnimationMappingFrame).ValueFloat;
		const auto& Request = F.Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingRequest).ValueInt32;
		bool Seen[2] = {};
		for (uint32 Serial = 1; Serial <= 32; ++Serial)
		{
			const int32 Expected = SelectClip(Reference, F.Context.sessionSeed, 0, 0, 5, Serial);
			if (!TestTrue(TEXT("Draw stays in the attack range"), Expected == 1 || Expected == 2)) return false;
			Seen[Expected - 1] = true;
			Cursor = -1.f;
			F.Tick(float(Serial));
			TestEqual(TEXT("Restart advances exactly once"), Restart, Serial);
			TestEqual(TEXT("Restart matches seeded draw"), Clip, Expected);
			TestEqual(TEXT("Restart clears previous event"), Request, INDEX_NONE);
			F.Tick(float(Serial) + 0.125f);
			TestEqual(TEXT("Only the selected slice fires"), Request, Expected == 1 ? 42 : 43);
		}
		TestTrue(TEXT("Both slices exercised"), Seen[0] && Seen[1]);
		TestEqual(TEXT("Shared frames across clips never overlap"), F.System.GetNotifyOverlapCount(), int64(0));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationEntryTest, "FluxPrime.High.AnimationEntry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationEntryTest::RunTest(const FString& Parameters)
{
	FAnimationMappingFixture F(false);
	F.AddWeightedAttack();
	F.System.Initialized(F.Context);
	if (!TestTrue(TEXT("Weighted playback initialized"), F.System.IsAllDataValid)) return false;
	const auto& Table = F.System.GetRuntimeNotifyTable();
	TestEqual(TEXT("Weighted sampler retained"), Table.StateClipRanges[5].SamplerOffset, 0);
	auto& State = F.Row<FFluxPrimeWrapperInt8>(TAG_AnimationMappingState).ValueInt8;
	auto& AnimState = F.Row<FFluxPrimeWrapperInt8>(TAG_AnimationMappingAnimState).ValueInt8;
	auto& Clip = F.Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingClip).ValueInt32;
	auto& Serial = F.Row<FFluxPrimeWrapperUint32>(TAG_AnimationMappingSerial).ValueUint32;
	auto& Cycle = F.Row<FFluxPrimeWrapperUint32>(TAG_AnimationMappingCycle).ValueUint32;
	auto& Cursor = F.Row<FFluxPrimeWrapperFloat>(TAG_AnimationMappingFrame).ValueFloat;
	auto& Request = F.Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingRequest).ValueInt32;
	TestEqual(TEXT("Instance custom data has eight floats"), F.Components[0]->PerInstanceSMCustomData.Num(), 8);
	FluxPrimeCustomDataLayout::SetReaction(*F.Components[0], 0, 2.0f, -0.75f);
	const auto CheckBlend = [&](float OldTime, float OldStart, float OldEnd, float Time, float Start, float End)
	{
		const float Expected[] = { OldTime, OldStart, OldEnd, Time, Start, End };
		for (int32 I = 0; I < 6; ++I)
		{
			TestEqual(FString::Printf(TEXT("Blend slot %d at %g"), I, Time), F.Components[0]->PerInstanceSMCustomData[I], Expected[I]);
		}
		TestEqual(TEXT("Animation leaves reaction time intact"), F.Components[0]->PerInstanceSMCustomData[6], 2.0f);
		TestEqual(TEXT("Animation leaves reaction angle intact"), F.Components[0]->PerInstanceSMCustomData[7], -0.75f);
	};

	State = AnimState = 5;
	Request = 42;
	Cycle = 99;
	F.Tick(2.25f);
	// Seed zero, entity zero, serial one selects column zero and aliases to ordinal one.
	TestEqual(TEXT("First equal-state entry uses the weighted alias"), Clip, 2);
	TestEqual(TEXT("First sample uses selected bounds"), Cursor, 11.f);
	TestEqual(TEXT("Entry drops stale request"), Request, INDEX_NONE);
	TestEqual(TEXT("Entry resets cycle"), Cycle, 0u);
	CheckBlend(2.25f, 11, 19, 2.25f, 11, 19);
	F.Tick(2.375f);
	TestEqual(TEXT("Steady tick keeps serial"), Serial, 1u);
	TestEqual(TEXT("Steady tick advances selected clip"), Cursor, 14.75f);

	State = 2;
	F.Tick(3.f);
	TestEqual(TEXT("Single clip at index zero is valid"), Clip, 0);
	CheckBlend(2.25f, 11, 19, 3, 0, 10);
	Cursor = -1.f;
	F.Tick(4.f);
	TestEqual(TEXT("Same-ordinal restart advances serial"), Serial, 3u);
	CheckBlend(3, 0, 10, 4, 0, 10);

	Clip = INDEX_NONE;
	Cursor = -1.f;
	Serial = 0;
	F.Tick(5.f);
	F.Tick(5.125f);
	TestEqual(TEXT("Reused equal-state row starts exactly once"), Serial, 4u);
	CheckBlend(5, 0, 10, 5, 0, 10);
	Clip = 1;
	F.Tick(6.f);
	TestEqual(TEXT("In-bounds foreign clip is rejected"), Clip, 0);
	CheckBlend(6, 0, 10, 6, 0, 10);
	AnimState = INDEX_NONE;
	F.Tick(7.f);
	TestEqual(TEXT("Invalid previous state cannot block target"), int32(AnimState), 2);
	CheckBlend(7, 0, 10, 7, 0, 10);

	State = 3;
	Request = 42;
	F.Tick(8.f);
	TestEqual(TEXT("Hole clears clip"), Clip, INDEX_NONE);
	TestEqual(TEXT("Hole clears notify"), Request, INDEX_NONE);
	TestEqual(TEXT("Hole clears cursor"), Cursor, -1.f);
	TestEqual(TEXT("Hole does not select"), Serial, 6u);
	State = 2;
	F.Tick(9.f);
	CheckBlend(9, 0, 10, 9, 0, 10);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationEntryPolicyTest, "FluxPrime.High.AnimationEntryPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationEntryPolicyTest::RunTest(const FString& Parameters)
{
	FAnimationMappingFixture F(false);
	F.AddWeightedAttack();
	auto& Attack = F.Animations[0]->DataAnimations[1];
	Attack.AnimationForceNotify = true;
	auto& Notify = Attack.Variants[1].Notifies.AddDefaulted_GetRef();
	Notify.AnimationNotifyTag = TAG_AnimationMappingNotify;
	Notify.AnimationNotifyFrame = 12;
	AddExpectedError(TEXT("missing or conflicting notify roles"), EAutomationExpectedErrorFlags::Contains, 2);
	F.System.Initialized(F.Context);
	TestFalse(TEXT("Unknown variant handler fails closed"), F.System.IsAllDataValid);
	FFluxPrimeTagFact Fact;
	Fact.Tag = TAG_AnimationMappingNotify;
	Fact.Role = EFluxPrimeConfigRole::Server;
	F.Context.notifyFacts.GameplayNotifyTags.Add(Fact);
	F.System.Initialized(F.Context);
	TestFalse(TEXT("Missing gameplay event on first clip fails"), F.System.IsAllDataValid);
	auto& First = Attack.Variants[0].Notifies.Add_GetRef(Notify);
	First.AnimationNotifyFrame = 21;
	F.System.Initialized(F.Context);
	if (!TestTrue(TEXT("Standalone gameplay supported"), F.System.IsAllDataValid)) return false;
	TestTrue(TEXT("Gameplay classified from facts"), F.System.GetRuntimeNotifyTable().StateClipRanges[5].AuthorityPolicy
		== EFluxPrimeAnimationAuthorityPolicy::Gameplay);
	Attack.bRerollOnLoop = true;
	AddExpectedError(TEXT("loop reroll requires proven cosmetic"), EAutomationExpectedErrorFlags::Contains, 1);
	F.System.Initialized(F.Context);
	TestFalse(TEXT("Even standalone gameplay cannot reroll"), F.System.IsAllDataValid);
	Attack.bRerollOnLoop = false;
	F.Context.networked = true;
	AddExpectedError(TEXT("requires replicated gameplay playback"), EAutomationExpectedErrorFlags::Contains, 2);
	F.System.Initialized(F.Context);
	TestFalse(TEXT("Network authority cannot activate gameplay variants"), F.System.IsAllDataValid);
	F.Context.hasAuthority = false;
	F.System.Initialized(F.Context);
	TestFalse(TEXT("Client cannot roll gameplay variants"), F.System.IsAllDataValid);
	F.Context.notifyFacts.GameplayNotifyTags.Reset();
	Fact.Role = EFluxPrimeConfigRole::Client;
	F.Context.notifyFacts.CosmeticNotifyTags.Add(Fact);
	F.System.Initialized(F.Context);
	TestTrue(TEXT("Proven client cosmetics can select locally"), F.System.IsAllDataValid);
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
	auto& Request = Fixture.Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingRequest).ValueInt32;
	Fixture.Tick(2.25f);
	TestEqual(TEXT("Moving game clock crosses frame five"), Request, 42);
	Fixture.World->RealTimeSeconds += 10.f;
	Fixture.System.ExecuteSystem(10.f, Fixture.Stores);
	TestEqual(TEXT("Real time cannot replay events"), Request, INDEX_NONE);
	TestEqual(TEXT("Pause freezes cursor"), Fixture.Row<FFluxPrimeWrapperFloat>(TAG_AnimationMappingFrame).ValueFloat, 7.5f);
	Fixture.Tick(2.65f);
	TestEqual(TEXT("Legacy wrap reaches a higher frame and still fires"), Request, 42);
	TestEqual(TEXT("Single wrap after frame five has one event"), Fixture.System.GetNotifyOverlapCount(), int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationFixedLoopsTest, "FluxPrime.High.AnimationFixedLoops",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationFixedLoopsTest::RunTest(const FString& Parameters)
{
	FAnimationMappingFixture F(false);
	F.AddWeightedAttack();
	auto& Walk = F.Animations[0]->DataAnimations[0].Variants[0];
	Walk.AnimationEndFrame = F.Animations[0]->Animations[0].EndFrame = 0;
	Walk.Notifies[0].AnimationNotifyFrame = 0;
	FFluxPrimeTagFact Gameplay;
	Gameplay.Tag = TAG_AnimationMappingNotify;
	Gameplay.Role = EFluxPrimeConfigRole::Server;
	F.Context.notifyFacts.GameplayNotifyTags.Add(Gameplay);
	F.System.Initialized(F.Context);
	if (!TestTrue(TEXT("Single-frame clip initializes"), F.System.IsAllDataValid)) return false;
	auto& State = F.Row<FFluxPrimeWrapperInt8>(TAG_AnimationMappingState).ValueInt8;
	auto& Request = F.Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingRequest).ValueInt32;
	auto& Cycle = F.Row<FFluxPrimeWrapperUint32>(TAG_AnimationMappingCycle).ValueUint32;
	auto& Cursor = F.Row<FFluxPrimeWrapperFloat>(TAG_AnimationMappingFrame).ValueFloat;
	F.Row<FVector>(TAG_AnimationMappingTarget).X = 500.f;
	State = 2;
	F.Tick(0.f);
	TestEqual(TEXT("No first sample event"), Request, INDEX_NONE);
	F.Tick(1.f / 30.f);
	TestEqual(TEXT("Force includes first frame on exact wrap outside cell"), Request, 42);
	TestEqual(TEXT("One frame is one complete cycle"), Cycle, 1u);
	TestEqual(TEXT("One event has no overlap"), F.System.GetNotifyOverlapCount(), int64(0));
	F.Tick(1.f);
	TestEqual(TEXT("Large fixed hitch consumes all cycles"), Cycle, 30u);
	TestEqual(TEXT("Identical repeated frames stay at zero"), Cursor, 0.f);
	TestEqual(TEXT("Repeated events count once"), F.System.GetNotifyOverlapCount(), int64(1));
	F.Context.hasAuthority = false;
	F.System.Initialized(F.Context);
	F.Tick(2.f);
	TestEqual(TEXT("Client cannot dispatch forced gameplay"), Request, INDEX_NONE);
	TestEqual(TEXT("Client still advances"), Cycle, 60u);
	State = 5;
	F.Tick(3.f);
	const int32 Clip = F.Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingClip).ValueInt32;
	F.Tick(4.f);
	TestEqual(TEXT("Default loop retains selected variant"), F.Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingClip).ValueInt32, Clip);
	TestEqual(TEXT("No old clip events"), Request, INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationRerollTest, "FluxPrime.High.AnimationReroll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationRerollTest::RunTest(const FString& Parameters)
{
	FAnimationMappingFixture F(false);
	F.AddCosmeticLoops();
	if (!TestTrue(TEXT("Cosmetic loops enabled"), F.System.IsAllDataValid)) return false;
	auto& Clip = F.Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingClip).ValueInt32;
	auto& Cursor = F.Row<FFluxPrimeWrapperFloat>(TAG_AnimationMappingFrame).ValueFloat;
	auto& Request = F.Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingRequest).ValueInt32;
	auto& Cycle = F.Row<FFluxPrimeWrapperUint32>(TAG_AnimationMappingCycle).ValueUint32;
	const auto& Blend = F.Components[0]->PerInstanceSMCustomData;
	F.Tick(0.f);
	TestEqual(TEXT("Seeded first pick"), Clip, 1);
	TestEqual(TEXT("Initial head suppressed"), Request, INDEX_NONE);
	F.Tick(11.f / 30.f);
	TestEqual(TEXT("Exact wrap selects short clip"), Clip, 2);
	TestEqual(TEXT("No overshoot at boundary"), Cursor, 11.f);
	TestEqual(TEXT("Incoming head beats outgoing tail"), Request, 43);
	TestEqual(TEXT("Tail and head overlap once"), F.System.GetNotifyOverlapCount(), int64(1));
	TestEqual(TEXT("Old blend bounds"), Blend[1], 20.f);
	TestEqual(TEXT("New blend bounds"), Blend[4], 11.f);
	F.Tick(12.f / 30.f);
	TestEqual(TEXT("No old slice leakage"), Request, INDEX_NONE);
	F.Tick(33.f / 30.f);
	TestEqual(TEXT("Two more loops including repeated long pick"), Cycle, 3u);
	TestEqual(TEXT("Seeded repeated clip"), Clip, 1);
	TestTrue(TEXT("Residual crosses unequal lengths"), FMath::IsNearlyEqual(Cursor, 22.f, 0.0001f));
	TestEqual(TEXT("Last head wins across segments"), Request, 43);
	TestEqual(TEXT("Only one more overlap"), F.System.GetNotifyOverlapCount(), int64(2));
	TestTrue(TEXT("Final outgoing start"), FMath::IsNearlyEqual(Blend[0], 20.f / 30.f));
	TestTrue(TEXT("Same pick refreshes blend time"), FMath::IsNearlyEqual(Blend[3], 31.f / 30.f));
	TestEqual(TEXT("Ordinary loops keep restart serial"), F.Row<FFluxPrimeWrapperUint32>(TAG_AnimationMappingSerial).ValueUint32, 1u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationHitchTest, "FluxPrime.High.AnimationHitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationHitchTest::RunTest(const FString& Parameters)
{
	for (bool bFiltered : { false, true })
	{
		FAnimationMappingFixture F(false);
		F.AddCosmeticLoops();
		if (!TestTrue(TEXT("Hitch fixture initialized"), F.System.IsAllDataValid)) return false;
		auto& Target = F.Row<FVector>(TAG_AnimationMappingTarget);
		auto& Request = F.Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingRequest).ValueInt32;
		auto& Cycle = F.Row<FFluxPrimeWrapperUint32>(TAG_AnimationMappingCycle).ValueUint32;
		auto& Cursor = F.Row<FFluxPrimeWrapperFloat>(TAG_AnimationMappingFrame).ValueFloat;
		F.Tick(0.f);
		if (bFiltered) Target.X = 500.f;
		// Seed zero lengths are 11, 9, 11, 11, 11, 11, 11, 9, 9, 11.
		F.Tick(105.f / 30.f);
		TestEqual(TEXT("Bounded to eight draws"), Cycle, 8u);
		TestEqual(TEXT("Cell gates requests only"), Request, bFiltered ? INDEX_NONE : 43);
		TestEqual(TEXT("Final paid clip"), F.Row<FFluxPrimeWrapperInt32>(TAG_AnimationMappingClip).ValueInt32, 2);
		Target.X = 0.f;
		F.Tick(105.f / 30.f);
		TestEqual(TEXT("Pause retains unpaid work"), Cycle, 8u);
		TestEqual(TEXT("Pause clears request"), Request, INDEX_NONE);
		F.Tick(106.f / 30.f);
		TestEqual(TEXT("Debt paid after resume"), Cycle, 10u);
		TestTrue(TEXT("Residual from original clock"), FMath::IsNearlyEqual(Cursor, 22.f, 0.0001f));
		TestEqual(TEXT("No suppressed backlog on re-entry"), Request, bFiltered ? INDEX_NONE : 43);
		TestEqual(TEXT("Overlap once per emitting tick"), F.System.GetNotifyOverlapCount(), int64(bFiltered ? 0 : 2));
		F.Tick(114.5f / 30.f);
		TestEqual(TEXT("Next live tail still dispatches"), Request, 42);
	}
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
	TestEqual(TEXT("All slots allocated"), system.GetRuntimeNotifyTable().StateClipRanges.Num(), 4);

	{
		FAnimationMappingFixture Fixture(false);
		if (!TestTrue(TEXT("Sparse global state ids initialize"), Fixture.System.IsAllDataValid)) return false;
		const auto& Table = Fixture.System.GetRuntimeNotifyTable();
		TestEqual(TEXT("Mapping is sized to the global state table"), Table.StateClipRanges.Num(), 6);
		for (int32 State = 0; State < 6; ++State)
		{
			TestEqual(TEXT("Only walk and attack are authored"), Table.StateClipRanges[State].Count,
				State == 2 || State == 5 ? 1 : 0);
		}
		const auto& Walk = Table.FlatClips[Table.StateClipRanges[2].Start];
		const auto& Attack = Table.FlatClips[Table.StateClipRanges[5].Start];
		TestEqual(TEXT("Walk start"), int32(Walk.StartFrame), 0);
		TestEqual(TEXT("Walk end"), int32(Walk.EndFrame), 10);
		TestTrue(TEXT("Walk forces notify"), Table.StateClipRanges[2].bForceNotify);
		TestEqual(TEXT("Walk notify slice"), Walk.NotifyRange.Count, 1);
		TestEqual(TEXT("Attack start"), int32(Attack.StartFrame), 20);
		TestEqual(TEXT("Attack end"), int32(Attack.EndFrame), 30);
		TestEqual(TEXT("Attack uses the second bake"), Attack.VATIndex, 1);

		Fixture.Row<FFluxPrimeWrapperInt8>(TAG_AnimationMappingState).ValueInt8 = 5;
		Fixture.Row<FFluxPrimeWrapperInt8>(TAG_AnimationMappingAnimState).ValueInt8 = 5;
		Fixture.Row<FFluxPrimeWrapperFloat>(TAG_AnimationMappingFrame).ValueFloat = -1.f;
		Fixture.Tick(3.f);
		Fixture.Tick(3.1f);
		TestEqual(TEXT("Unbound equal-state spawn starts once"), Fixture.Components[0]->PerInstanceSMCustomData[3], 3.f);
		TestEqual(TEXT("Unbound spawn initializes blend source"), Fixture.Components[0]->PerInstanceSMCustomData[1], 20.f);

		auto& Variants = Fixture.Animations[0]->DataAnimations[1].Variants;
		const auto AttackCopy = Variants[0];
		Variants.Add(AttackCopy);
		AddExpectedError(TEXT("requires variant playback"), EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("Multi-clip playback requires bindings"), Fixture.System.InitializeAnimationMapping(Fixture.Animations, 6));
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
