#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "NativeGameplayTags.h"
#include "UObject/UnrealType.h"
#include "Modules/FluxPrimeCrowdsSystemsModule.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationId, "FluxPrime.Tests.Relocation.Id");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationState, "FluxPrime.Tests.Relocation.State");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationAnim, "FluxPrime.Tests.Relocation.Anim");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationTime, "FluxPrime.Tests.Relocation.Time");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationFrame, "FluxPrime.Tests.Relocation.Frame");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationCell, "FluxPrime.Tests.Relocation.Cell");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationLocation, "FluxPrime.Tests.Relocation.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationNotify, "FluxPrime.Tests.Relocation.Notify");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationAlive, "FluxPrime.Tests.Relocation.Alive");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationPool, "FluxPrime.Tests.Relocation.Pool");

namespace
{
struct FAnimationRelocationFixture
{
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;
	TArray<TObjectPtr<UFluxPrimeAnimationData>> Animations;
	TArray<TObjectPtr<UFluxPrimeCrowdsIdentity>> Identities;
	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	UFluxPrimeSystemsConfiguration* Configuration = NewObject<UFluxPrimeSystemsConfiguration>();
	FFluxPrimeCrowdsSystemsModule Module;

	template<typename T>
	T& Property(UScriptStruct* Type, void* Object, const TCHAR* Name)
	{
		return *FindFProperty<FStructProperty>(Type, Name)->ContainerPtrToValuePtr<T>(Object);
	}

	template<typename T>
	T* Buffer(FGameplayTag Tag, int32 Archetype = 0)
	{
		return reinterpret_cast<T*>(Stores[Archetype].GetRawBufferData(Stores[Archetype].GetDataID(Tag)));
	}

	void Add(FFluxPrimeDataConfig& Config, FGameplayTag Tag, UScriptStruct* Type, int32 NumInstances)
	{
		Config.EntityDataTag = Tag;
		Config.ExpectedStructType = Type;
		for (FFluxPrimeArchetypeDataStore& Store : Stores)
		{
			if (Store.GetDataID(Tag) == INDEX_NONE)
			{
				Store.AddBuffer(Tag, Type, Type->GetStructureSize(), NumInstances);
			}
		}
	}

	FAnimationRelocationFixture(bool WithAnimation = true, bool Duplicates = false, int32 NumArchetypes = 1,
		int32 NumInstances = 5, bool bRegisterComponents = false)
	{
		Stores.SetNum(NumArchetypes);
		Catalog.SetNum(NumArchetypes);
		for (int32 Arch = 0; Arch < NumArchetypes; ++Arch)
		{
			Stores[Arch].SetTotalEntityCount(NumInstances);
			Stores[Arch].SetActiveEntityCount(NumInstances);

			UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(World);
			Component->SetNumCustomDataFloats(FluxPrimeCustomDataLayout::TotalCustomDataFloatCount);
			for (int32 Row = 0; Row < NumInstances; ++Row)
			{
				Component->AddInstance(FTransform::Identity);
			}
			if (bRegisterComponents)
			{
				Component->RegisterComponentWithWorld(World);
			}
			Components.Add(Component);

			UFluxPrimeAnimationData* AnimData = NewObject<UFluxPrimeAnimationData>();
			AnimData->SampleRate = 30.0f;
			AnimData->NumFrames = 130;
			AnimData->Animations.SetNum(2);
			AnimData->DataAnimations.SetNum(2);
			for (int32 State = 0; State < 2; ++State)
			{
				auto& Definition = AnimData->DataAnimations[State];
				Definition.StateTag = State == 0 ? TAG_RelocationState : TAG_RelocationAnim;
				auto& Bake = AnimData->Animations[State];
				Bake.StartFrame = State * 100;
				Bake.EndFrame = State * 100 + 29;
				auto& Clip = Definition.Variants.AddDefaulted_GetRef();
				Clip.AnimationIndex = State;
				Clip.AnimationStartFrame = Bake.StartFrame;
				Clip.AnimationEndFrame = Bake.EndFrame;
				Definition.AnimationForceNotify = true;
				FFluxCrowdsAnimationNotify& Notify = Clip.Notifies.AddDefaulted_GetRef();
				Notify.AnimationNotifyTag = TAG_RelocationNotify;
				Notify.AnimationNotifyFrame = State * 100 + 15;
			}
			Animations.Add(AnimData);
			Identities.Add(NewObject<UFluxPrimeCrowdsIdentity>());
		}

		FInstancedStruct AnimationFragment = FInstancedStruct::Make(FFluxPrimeAnimationSystem());
		auto& Animation = AnimationFragment.GetMutable<FFluxPrimeAnimationSystem>();
		auto& A = Property<FAnimationSystemDataTagConfig>(Animation.StaticStruct(), &Animation, TEXT("DataTagConfig"));
		Add(A.EntityDataIdConfig, TAG_RelocationId, FFluxPrimeWrapperInt16::StaticStruct(), NumInstances);
		Add(A.EntityDataStateConfig, TAG_RelocationState, FFluxPrimeWrapperInt8::StaticStruct(), NumInstances);
		Add(A.EntityDataAnimStateConfig, TAG_RelocationAnim, FFluxPrimeWrapperInt8::StaticStruct(), NumInstances);
		Add(A.EntityDataStartTimeAnimConfig, TAG_RelocationTime, FFluxPrimeWrapperFloat::StaticStruct(), NumInstances);
		Add(A.EntityDataPreviousFrameAnimConfig, TAG_RelocationFrame, FFluxPrimeWrapperFloat::StaticStruct(), NumInstances);
		Add(A.EntityDataCellIdConfig, TAG_RelocationCell, FFluxPrimeWrapperInt32::StaticStruct(), NumInstances);
		Add(A.EntityDataTargetLocationConfig, TAG_RelocationLocation, TBaseStructure<FVector>::Get(), NumInstances);
		Add(A.EntityDataRequestAnimationNotifyConfig, TAG_RelocationNotify, FFluxPrimeWrapperInt32::StaticStruct(), NumInstances);
		auto& Grid = Property<FFluxPrimeSpatialGridSystem>(Animation.StaticStruct(), &Animation, TEXT("SpatialGridSystem"));
		auto& G = Property<FSpatialGridSystemDataTagConfig>(Grid.StaticStruct(), &Grid, TEXT("DataTagConfig"));
		G.EntityDataLocationConfig.EntityDataTag = TAG_RelocationLocation;
		G.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		G.EntityDataCellIdConfig.EntityDataTag = TAG_RelocationCell;
		G.EntityDataCellIdConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();
		if (WithAnimation)
		{
			Configuration->SystemFragments.Add(AnimationFragment);
			if (Duplicates) Configuration->SystemFragments.Add(AnimationFragment);
		}
		FInstancedStruct CompactFragment = FInstancedStruct::Make(FFluxPrimeCrowdsCompactSystem());
		auto& Compact = CompactFragment.GetMutable<FFluxPrimeCrowdsCompactSystem>();
		auto& C = Property<FCompactSystemDataTagConfig>(Compact.StaticStruct(), &Compact, TEXT("DataTagConfig"));
		Add(C.EntityDataIdConfig, TAG_RelocationId, FFluxPrimeWrapperInt16::StaticStruct(), NumInstances);
		Add(C.EntityDataConditionAliveConfig, TAG_RelocationAlive, FFluxPrimeWrapperBool::StaticStruct(), NumInstances);
		Add(C.EntityDataRequestBackToPoolConfig, TAG_RelocationPool, FFluxPrimeWrapperBool::StaticStruct(), NumInstances);
		Configuration->SystemFragments.Add(CompactFragment);
		if (Duplicates) Configuration->SystemFragments.Add(CompactFragment);
		FindFProperty<FObjectPropertyBase>(Module.StaticStruct(), TEXT("SystemsConfiguration"))
			->SetObjectPropertyValue_InContainer(&Module, Configuration);
		FFluxPrimeCrowdsSystemsModuleContext Context;
		Context.world = World;
		Context.crowdsComponents = &Components;
		Context.resolvedAnimationData = &Animations;
		Context.resolvedIdentities = &Identities;
		Context.entityCatalog = &Catalog;
		Context.dataStores = &Stores;
		Context.hasAuthority = true;
		Context.globalStateCount = 2;
		Context.getStateID = [](FGameplayTag Tag) { return Tag == TAG_RelocationState ? 0 : 1; };
		Context.getNotifyID = [](FGameplayTag) { return 42; };
		Module.InitializeSystems(Context);
		for (int32 Arch = 0; Arch < NumArchetypes; ++Arch)
		{
			for (int32 Row = 0; Row < NumInstances; ++Row)
			{
				Buffer<FFluxPrimeWrapperBool>(TAG_RelocationAlive, Arch)[Row].ValueBool = true;
				Buffer<FFluxPrimeWrapperBool>(TAG_RelocationPool, Arch)[Row].ValueBool = false;
				Buffer<FFluxPrimeWrapperInt16>(TAG_RelocationId, Arch)[Row].ValueInt16 = static_cast<int16>(Row);
				Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationTime, Arch)[Row].ValueFloat = -0.625f;
				Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationFrame, Arch)[Row].ValueFloat = 18.75f;
				Buffer<FFluxPrimeWrapperInt32>(TAG_RelocationNotify, Arch)[Row].ValueInt32 = INDEX_NONE;
				for (int32 Field = 0; Field < FluxPrimeCustomDataLayout::TotalCustomDataFloatCount; ++Field)
				{
					Components[Arch]->SetCustomDataValue(Row, Field,
						static_cast<float>(Arch * 10000 + Row * 100 + Field) + 0.25f, false);
				}
			}
		}
	}

	void Remove(int32 Row, int32 Archetype = 0)
	{
		Buffer<FFluxPrimeWrapperBool>(TAG_RelocationAlive, Archetype)[Row].ValueBool = false;
		Buffer<FFluxPrimeWrapperBool>(TAG_RelocationPool, Archetype)[Row].ValueBool = true;
	}

	~FAnimationRelocationFixture()
	{
		for (TObjectPtr<UInstancedStaticMeshComponent>& Component : Components)
		{
			if (Component && Component->IsRegistered())
			{
				Component->UnregisterComponent();
			}
		}
		World->DestroyWorld(false);
	}
};
}

#include "Modules/FluxPrimeCrowdsSpawnerModule.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationClip, "FluxPrime.Tests.Relocation.Clip");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationSerial, "FluxPrime.Tests.Relocation.Serial");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationCycle, "FluxPrime.Tests.Relocation.Cycle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationPending, "FluxPrime.Tests.Relocation.Pending");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationRotation, "FluxPrime.Tests.Relocation.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationWaypoint, "FluxPrime.Tests.Relocation.Waypoint");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RelocationAbility, "FluxPrime.Tests.Relocation.Ability");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationPlaybackRelocationTest, "FluxPrime.High.AnimationPlaybackRelocation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationPlaybackRelocationTest::RunTest(const FString& Parameters)
{
	constexpr int32 Count = 5;
	FAnimationRelocationFixture F(true, false, 1, Count);
	auto& Store = F.Stores[0];
	auto* Compact = F.Module.GetSystem<FFluxPrimeCrowdsCompactSystem>();
	auto* Animation = F.Module.GetSystem<FFluxPrimeAnimationSystem>();
	if (!TestTrue(TEXT("Compaction and animation initialized"), Compact && Animation)) return false;

	// Bind the client spawner to the same pool so reuse exercises the production reset.
	FFluxPrimeCrowdsSpawnerModule Spawner;
	auto& C = Spawner.DataTagConfig;
	F.Add(C.EntityDataLocationConfig, TAG_RelocationLocation, TBaseStructure<FVector>::Get(), Count);
	F.Add(C.EntityDataRotationConfig, TAG_RelocationRotation, TBaseStructure<FRotator>::Get(), Count);
	F.Add(C.EntityDataCurrentWaypointLocationConfig, TAG_RelocationWaypoint, TBaseStructure<FVector>::Get(), Count);
	F.Add(C.EntityDataStateConfig, TAG_RelocationState, FFluxPrimeWrapperInt8::StaticStruct(), Count);
	F.Add(C.EntityDataConditionConfig, TAG_RelocationAlive, FFluxPrimeWrapperBool::StaticStruct(), Count);
	F.Add(C.EntityDataRequestBackToPoolConfig, TAG_RelocationPool, FFluxPrimeWrapperBool::StaticStruct(), Count);
	F.Add(C.EntityDataRequestAbilityConfig, TAG_RelocationAbility, FFluxPrimeWrapperBool::StaticStruct(), Count);
	F.Add(C.EntityDataRequestAnimationNotifyConfig, TAG_RelocationNotify, FFluxPrimeWrapperInt32::StaticStruct(), Count);
	F.Add(C.EntityDataStartTimeAnimationConfig, TAG_RelocationTime, FFluxPrimeWrapperFloat::StaticStruct(), Count);
	F.Add(C.EntityDataPreviousAnimationFrameConfig, TAG_RelocationFrame, FFluxPrimeWrapperFloat::StaticStruct(), Count);
	F.Add(C.EntityDataIdConfig, TAG_RelocationId, FFluxPrimeWrapperInt16::StaticStruct(), Count);
	auto& Playback = C.PlaybackRows.AddDefaulted_GetRef();
	F.Add(Playback.ActiveClipIndex, TAG_RelocationClip, FFluxPrimeWrapperInt32::StaticStruct(), Count);
	F.Add(Playback.RestartSerial, TAG_RelocationSerial, FFluxPrimeWrapperUint32::StaticStruct(), Count);
	F.Add(Playback.Cycle, TAG_RelocationCycle, FFluxPrimeWrapperUint32::StaticStruct(), Count);
	F.Add(Playback.PendingSample, TAG_RelocationPending, FFluxPrimePendingAnimationSample::StaticStruct(), Count);
	Spawner.Initialized(F.Stores, false);
	if (!TestTrue(TEXT("Client playback bindings resolve"), Spawner.IsAllDataValid)) return false;

	auto* Clips = F.Buffer<FFluxPrimeWrapperInt32>(TAG_RelocationClip);
	auto* Serials = F.Buffer<FFluxPrimeWrapperUint32>(TAG_RelocationSerial);
	auto* Cycles = F.Buffer<FFluxPrimeWrapperUint32>(TAG_RelocationCycle);
	auto* Pending = F.Buffer<FFluxPrimePendingAnimationSample>(TAG_RelocationPending);
	auto* Times = F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationTime);
	auto* Frames = F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationFrame);
	auto* Requests = F.Buffer<FFluxPrimeWrapperInt32>(TAG_RelocationNotify);
	// Compact directly so playback cannot advance the cursor or consume a pending correction.
	for (int32 Row = 0; Row < Count; ++Row)
	{
		Clips[Row].ValueInt32 = Row;
		Serials[Row].ValueUint32 = 100u + Row;
		Cycles[Row].ValueUint32 = 20u + Row;
		Pending[Row].ClipIndex = (Row + 1) % Count;
		Pending[Row].RestartSerial = 200u + Row;
		Pending[Row].LocalStartSeconds = Row + 0.125f;
		Times[Row].ValueFloat = 70000.625f + Row;
		Frames[Row].ValueFloat = Row + 0.75f;
		Requests[Row].ValueInt32 = 42 + Row;
		F.Components[0]->SetCustomDataValue(Row, 3, Times[Row].ValueFloat, false);
	}
	auto CheckSurvivor = [&](int32 Row, int32 Original)
	{
		TestEqual(TEXT("Correct survivor"), int32(F.Buffer<FFluxPrimeWrapperInt16>(TAG_RelocationId)[Row].ValueInt16), Original);
		TestEqual(TEXT("Active clip follows survivor"), Clips[Row].ValueInt32, Original);
		TestEqual(TEXT("Serial follows survivor"), Serials[Row].ValueUint32, 100u + Original);
		TestEqual(TEXT("Cycle follows survivor"), Cycles[Row].ValueUint32, 20u + Original);
		TestEqual(TEXT("Pending clip remains separate"), Pending[Row].ClipIndex, (Original + 1) % Count);
		TestEqual(TEXT("Pending serial follows survivor"), Pending[Row].RestartSerial, 200u + Original);
		TestEqual(TEXT("Pending time follows survivor"), Pending[Row].LocalStartSeconds, Original + 0.125f);
		TestEqual(TEXT("Start time follows survivor"), Times[Row].ValueFloat, 70000.625f + Original);
		TestEqual(TEXT("Cursor follows survivor"), Frames[Row].ValueFloat, Original + 0.75f);
		TestEqual(TEXT("Notify follows survivor"), Requests[Row].ValueInt32, 42 + Original);
		const auto& Data = F.Components[0]->PerInstanceSMCustomData;
		for (int32 Field = 0; Field < FluxPrimeCustomDataLayout::TotalCustomDataFloatCount; ++Field)
		{
			const float Expected = Field == 3 ? 70000.625f + Original : Original * 100 + Field + 0.25f;
			TestEqual(TEXT("Custom data follows survivor"), Data[Row * FluxPrimeCustomDataLayout::TotalCustomDataFloatCount + Field], Expected);
		}
	};

	const uint32 Before = Store.GetCompactionGeneration();
	F.Remove(0);
	F.Remove(1);
	Compact->ExecuteSystem(0.f, F.Stores);
	TestEqual(TEXT("Two removals leave three rows"), Store.GetActiveEntityCount(), 3);
	TestEqual(TEXT("Generation advances per swap"), Store.GetCompactionGeneration(), Before + 2u);
	const auto Stats = Animation->GetLastRelocatorStats();
	TestEqual(TEXT("Each moved survivor relocates once"), Stats.RelocatedRowCount, int64(2));
	TestEqual(TEXT("One compact batch"), Stats.BatchFlushCount, int64(1));
	TestEqual(TEXT("One dirty archetype"), Stats.MarkRenderStateDirtyCallCount, int64(1));
	CheckSurvivor(0, 4);
	CheckSurvivor(1, 3);
	CheckSurvivor(2, 2);

	F.Remove(2);
	Compact->ExecuteSystem(0.f, F.Stores);
	TestEqual(TEXT("Tail removed"), Store.GetActiveEntityCount(), 2);
	TestEqual(TEXT("No generation change for tail"), Store.GetCompactionGeneration(), Before + 2u);
	const auto TailStats = Animation->GetLastRelocatorStats();
	TestEqual(TEXT("No tail relocation"), TailStats.RelocatedRowCount, Stats.RelocatedRowCount);
	TestEqual(TEXT("No dirty call for tail"), TailStats.MarkRenderStateDirtyCallCount, Stats.MarkRenderStateDirtyCallCount);

	TMap<FName, int8> Types;
	F.Identities[0]->Identity = TEXT("Relocation");
	Types.Add(F.Identities[0]->Identity, 0);
	FFluxPrimeCrowdsSpawnerComponentContext Context{};
	Context.getStateID = [](FGameplayTag) { return 0; };
	Context.newState = TAG_RelocationState;
	Context.identity = F.Identities[0];
	Context.crowdsTypes = &Types;
	Context.dataStores = &F.Stores;
	Context.resetPresentation = [&F](int32 Archetype, int32 Row)
	{
		FluxPrimeCustomDataLayout::SetReaction(*F.Components[Archetype], Row,
			FluxPrimeCustomDataLayout::DefaultReactionStartTime, FluxPrimeCustomDataLayout::DefaultReactionAngle);
	};
	// Reuse the unswapped tail first and then both swapped-out slots.
	for (int32 Row = 2; Row < Count; ++Row)
	{
		Spawner.SpawnNetCrowd(Context);
		TestEqual(TEXT("Reused slot becomes active"), Store.GetActiveEntityCount(), Row + 1);
		TestEqual(TEXT("Clip invalidated"), Clips[Row].ValueInt32, INDEX_NONE);
		TestEqual(TEXT("Serial reset"), Serials[Row].ValueUint32, 0u);
		TestEqual(TEXT("Cycle reset"), Cycles[Row].ValueUint32, 0u);
		TestEqual(TEXT("Pending clip cleared"), Pending[Row].ClipIndex, INDEX_NONE);
		TestEqual(TEXT("Pending serial cleared"), Pending[Row].RestartSerial, 0u);
		TestEqual(TEXT("Pending time cleared"), Pending[Row].LocalStartSeconds, 0.f);
		TestEqual(TEXT("Start time reset"), Times[Row].ValueFloat, 0.f);
		TestEqual(TEXT("Cursor reset"), Frames[Row].ValueFloat, -1.f);
		TestEqual(TEXT("Notify cleared"), Requests[Row].ValueInt32, INDEX_NONE);
		const int32 Offset = Row * FluxPrimeCustomDataLayout::TotalCustomDataFloatCount;
		TestEqual(TEXT("Reuse clears the reaction start time"), F.Components[0]->PerInstanceSMCustomData[Offset + 6], -100.0f);
		TestEqual(TEXT("Reuse clears the reaction angle"), F.Components[0]->PerInstanceSMCustomData[Offset + 7], 0.0f);
	}
	TestEqual(TEXT("Reuse does not swap rows"), Store.GetCompactionGeneration(), Before + 2u);
	CheckSurvivor(0, 4);
	CheckSurvivor(1, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationVariantRelocationTest, "FluxPrime.High.AnimationVariantRelocation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationVariantRelocationTest::RunTest(const FString& Parameters)
{
	constexpr int32 Count = 2;
	FAnimationRelocationFixture F(true, false, 1, Count);
	auto* Animation = F.Module.GetSystem<FFluxPrimeAnimationSystem>();
	auto* Compact = F.Module.GetSystem<FFluxPrimeCrowdsCompactSystem>();
	if (!TestTrue(TEXT("Animation and compaction available"), Animation && Compact)) return false;

	auto& Config = F.Property<FAnimationSystemDataTagConfig>(Animation->StaticStruct(), Animation, TEXT("DataTagConfig"));
	auto& Rows = Config.PlaybackRows.AddDefaulted_GetRef();
	F.Add(Rows.ActiveClipIndex, TAG_RelocationClip, FFluxPrimeWrapperInt32::StaticStruct(), Count);
	F.Add(Rows.RestartSerial, TAG_RelocationSerial, FFluxPrimeWrapperUint32::StaticStruct(), Count);
	F.Add(Rows.Cycle, TAG_RelocationCycle, FFluxPrimeWrapperUint32::StaticStruct(), Count);
	F.Add(Rows.PendingSample, TAG_RelocationPending, FFluxPrimePendingAnimationSample::StaticStruct(), Count);

	// State one reuses bake zero as its second variant (ordinal 1, global clip 2).
	auto& States = F.Animations[0]->DataAnimations;
	States[1].Variants.Add(States[0].Variants[0]);
	FFluxPrimeAnimationSystemsContext Context;
	Context.world = F.World;
	Context.componentsISMC = &F.Components;
	Context.resolvedAnimationData = &F.Animations;
	Context.dataStores = &F.Stores;
	Context.globalStateCount = 2;
	Context.getStateID = [](FGameplayTag Tag) { return Tag == TAG_RelocationState ? 0 : 1; };
	Context.getNotifyID = [](FGameplayTag) { return 42; };
	Context.hasAuthority = false;
	Context.networked = Context.replicatedPlayback = true;
	auto& Fact = Context.notifyFacts.GameplayNotifyTags.AddDefaulted_GetRef();
	Fact.Tag = TAG_RelocationNotify;
	Fact.Role = EFluxPrimeConfigRole::Server;
	Animation->Initialized(Context);
	if (!TestTrue(TEXT("Client variant bindings resolve"), Animation->IsAllDataValid)) return false;

	auto* Clips = F.Buffer<FFluxPrimeWrapperInt32>(TAG_RelocationClip);
	Clips[0].ValueInt32 = Clips[1].ValueInt32 = INDEX_NONE;
	F.Buffer<FFluxPrimeWrapperInt8>(TAG_RelocationState)[1].ValueInt8 = 1;
	auto& Sample = F.Buffer<FFluxPrimePendingAnimationSample>(TAG_RelocationPending)[1];
	auto Present = [&](int32 Clip, uint32 Serial, float Start)
	{
		Sample.ClipIndex = Clip;
		Sample.RestartSerial = Serial;
		Sample.LocalStartSeconds = Start;
		F.World->TimeSeconds = Start + 0.125f;
		Animation->ExecuteSystem(0.f, F.Stores);
	};
	Present(1, 101u, 70000.125f);
	Present(2, 102u, 70000.625f);
	TestEqual(TEXT("Second variant is active before compaction"), Clips[1].ValueInt32, 2);
	F.Remove(0);
	Compact->ExecuteSystem(0.f, F.Stores);
	TestEqual(TEXT("Only the variant survivor remains"), F.Stores[0].GetActiveEntityCount(), 1);
	TestEqual(TEXT("Relocated cursor keeps its fractional frame"),
		F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationFrame)[0].ValueFloat, 3.75f);
	F.World->TimeSeconds = 70001.25f;
	Animation->ExecuteSystem(0.f, F.Stores);
	TestEqual(TEXT("No fallback to ordinal zero"), Clips[0].ValueInt32, 2);
	TestEqual(TEXT("No restart on relocation"),
		F.Buffer<FFluxPrimeWrapperUint32>(TAG_RelocationSerial)[0].ValueUint32, 102u);
	TestEqual(TEXT("Next tick advances the same variant"),
		F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationFrame)[0].ValueFloat, 18.75f);
	TestEqual(TEXT("Crossing frame 15 on the client emits no gameplay"),
		F.Buffer<FFluxPrimeWrapperInt32>(TAG_RelocationNotify)[0].ValueInt32, INDEX_NONE);
	const float Expected[] = { 70000.125f, 100.f, 129.f, 70000.625f, 0.f, 29.f };
	for (int32 Field = 0; Field < FluxPrimeCustomDataLayout::AnimationFloatCount; ++Field)
	{
		TestEqual(FString::Printf(TEXT("Relocated variant blend slot %d"), Field),
			F.Components[0]->PerInstanceSMCustomData[Field], Expected[Field]);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationRelocationTest, "FluxPrime.High.AnimationRelocation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationRelocationTest::RunTest(const FString& Parameters)
{
	for (bool Duplicates : {false, true})
	{
		FAnimationRelocationFixture F(true, Duplicates);
		F.Remove(0);
		F.Remove(3);
		F.Remove(4);
		F.Module.ExecuteModule(0, F.Stores);
		TestEqual(TEXT("Multiple removals leave two survivors"), F.Stores[0].GetActiveEntityCount(), 2);
		for (int32 Row = 0; Row < 2; ++Row)
		{
			const int32 Id = F.Buffer<FFluxPrimeWrapperInt16>(TAG_RelocationId)[Row].ValueInt16;
			for (int32 Field = 0; Field < FluxPrimeCustomDataLayout::TotalCustomDataFloatCount; ++Field)
				TestEqual(TEXT("All eight custom floats follow the survivor"), F.Components[0]->PerInstanceSMCustomData[Row * FluxPrimeCustomDataLayout::TotalCustomDataFloatCount + Field], Id * 100 + Field + 0.25f);
			TestEqual(TEXT("Relocation preserves playback start"), F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationTime)[Row].ValueFloat, -0.625f);
			TestEqual(TEXT("Relocation preserves notify phase"), F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationFrame)[Row].ValueFloat, 18.75f);
		}
		F.Module.ExecuteModule(0, F.Stores);
		TestEqual(TEXT("Next animation tick retains playback start"), F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationTime)[0].ValueFloat, -0.625f);
		TestEqual(TEXT("Next animation tick retains notify phase"), F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationFrame)[0].ValueFloat, 18.75f);
		TestEqual(TEXT("No notify replay"), F.Buffer<FFluxPrimeWrapperInt32>(TAG_RelocationNotify)[0].ValueInt32, INDEX_NONE);
		F.Remove(1);
		F.Module.GetSystem<FFluxPrimeCrowdsCompactSystem>()->ExecuteSystem(0, F.Stores);
		TestEqual(TEXT("Tail removal leaves one survivor"), F.Stores[0].GetActiveEntityCount(), 1);
		for (int32 Field = 0; Field < FluxPrimeCustomDataLayout::TotalCustomDataFloatCount; ++Field)
			TestEqual(TEXT("Tail removal leaves survivor VAT untouched"), F.Components[0]->PerInstanceSMCustomData[Field], 200 + Field + 0.25f);
	}
	{
		FAnimationRelocationFixture F;
		F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationTime)[4].ValueFloat = -0.875f;
		F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationFrame)[4].ValueFloat = 26.25f;
		F.Buffer<FFluxPrimeWrapperInt32>(TAG_RelocationNotify)[4].ValueInt32 = 42;
		FInstancedStruct Copied = FInstancedStruct::Make(*F.Module.GetSystem<FFluxPrimeCrowdsCompactSystem>());
		F.Remove(0);
		Copied.GetMutable<FFluxPrimeCrowdsCompactSystem>().ExecuteSystem(0, F.Stores);
		for (int32 Field = 0; Field < FluxPrimeCustomDataLayout::TotalCustomDataFloatCount; ++Field)
			TestEqual(TEXT("Copied compact fragment retains complete VAT relocation"), F.Components[0]->PerInstanceSMCustomData[Field], 400 + Field + 0.25f);
		TestEqual(TEXT("Moved row retains its playback start"), F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationTime)[0].ValueFloat, -0.875f);
		TestEqual(TEXT("Moved row retains its notify phase"), F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationFrame)[0].ValueFloat, 26.25f);
		TestEqual(TEXT("Pending notify survives relocation"), F.Buffer<FFluxPrimeWrapperInt32>(TAG_RelocationNotify)[0].ValueInt32, 42);
	}
	TFunction<void(int32, int32, int32)> Detached;
	{
		FAnimationRelocationFixture F;
		Detached = F.Module.GetSystem<FFluxPrimeAnimationSystem>()->CreatePresentationRelocator();
		Detached(0, 4, 4);
		TestEqual(TEXT("Self relocation is a no-op"), F.Components[0]->PerInstanceSMCustomData[4 * FluxPrimeCustomDataLayout::TotalCustomDataFloatCount], 400.25f);
		Detached(0, -1, 0);
		Detached(9, 0, 1);
	}
	CollectGarbage(RF_NoFlags);
	Detached(0, 4, 0);
	FAnimationRelocationFixture Headless(false);
	Headless.Remove(0);
	Headless.Module.ExecuteModule(0, Headless.Stores);
	TestEqual(TEXT("Compaction works without animation"), Headless.Stores[0].GetActiveEntityCount(), 4);
	TestEqual(TEXT("Headless compaction moves the last entity"), Headless.Buffer<FFluxPrimeWrapperInt16>(TAG_RelocationId)[0].ValueInt16, static_cast<int16>(4));
	for (int32 Field = 0; Field < FluxPrimeCustomDataLayout::TotalCustomDataFloatCount; ++Field)
		TestEqual(TEXT("Without animation custom data stays untouched"), Headless.Components[0]->PerInstanceSMCustomData[Field], Field + 0.25f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationTimestampTest, "FluxPrime.High.AnimationTimestamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationTimestampTest::RunTest(const FString& Parameters)
{
	FAnimationRelocationFixture F;
	F.Stores[0].SetActiveEntityCount(1);
	auto* Animation = F.Module.GetSystem<FFluxPrimeAnimationSystem>();
	F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationTime)[0].ValueFloat = 70000.625f;
	F.Buffer<FFluxPrimeWrapperInt8>(TAG_RelocationState)[0].ValueInt8 = 1;
	Animation->ExecuteSystem(0, F.Stores);
	TestEqual(TEXT("State change retains full outgoing timestamp"), F.Components[0]->PerInstanceSMCustomData[0], 70000.625f);
	F.Buffer<FFluxPrimeWrapperFloat>(TAG_RelocationTime)[0].ValueFloat = 123.625f;
	F.Buffer<FFluxPrimeWrapperInt8>(TAG_RelocationState)[0].ValueInt8 = 0;
	Animation->ExecuteSystem(0, F.Stores);
	TestEqual(TEXT("Return state change retains fractional outgoing timestamp"), F.Components[0]->PerInstanceSMCustomData[0], 123.625f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsSystemsModuleValidationTest, "FluxPrime.High.SystemsModuleValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsSystemsModuleValidationTest::RunTest(const FString& Parameters)
{
	UFluxPrimeSystemsConfiguration* Configuration = NewObject<UFluxPrimeSystemsConfiguration>();

	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	Catalog.SetNum(1);
	TArray<TObjectPtr<UFluxPrimeCrowdsIdentity>> Identities;
	Identities.Add(NewObject<UFluxPrimeCrowdsIdentity>());
	TArray<TObjectPtr<UFluxPrimeAnimationData>> Animations;
	Animations.Add(NewObject<UFluxPrimeAnimationData>());

	FFluxPrimeCrowdsSystemsModule Module;
	FindFProperty<FObjectPropertyBase>(Module.StaticStruct(), TEXT("SystemsConfiguration"))
		->SetObjectPropertyValue_InContainer(&Module, Configuration);

	FFluxPrimeCrowdsSystemsModuleContext Context;
	Context.entityCatalog = &Catalog;
	Context.resolvedIdentities = &Identities;
	Context.resolvedAnimationData = &Animations;

	AddExpectedError(TEXT("cannot initialize: resolved identities"), EAutomationExpectedErrorFlags::Contains, 1);
	Module.InitializeSystems(Context);
	TestFalse(TEXT("Missing data stores invalidate the systems module"), Module.IsAllDataValid);

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Context.dataStores = &Stores;
	AddExpectedError(TEXT("cannot initialize: resolved identities"), EAutomationExpectedErrorFlags::Contains, 1);
	Module.InitializeSystems(Context);
	TestFalse(TEXT("Store/catalog count mismatch invalidates the systems module"), Module.IsAllDataValid);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationRelocationCoalescingTest, "FluxPrime.High.AnimationRelocationCoalescing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationRelocationCoalescingTest::RunTest(const FString& Parameters)
{
	// 1. Multi-kill measurement (50 simultaneous kills, 1 archetype of 100 instances):
	// compare unbatched standalone MarkRenderStateDirty calls vs coalesced CompactSystem execution.
	{
		constexpr int32 InstanceCount = 100;
		constexpr int32 KillCount = 50;

		FAnimationRelocationFixture UnbatchedFixture(true, false, 1, InstanceCount, true);
		TSharedPtr<FFluxPrimePresentationRelocatorStats> UnbatchedStats = MakeShared<FFluxPrimePresentationRelocatorStats>();
		TFunction<void(int32, int32, int32)> StandaloneRelocator =
			UnbatchedFixture.Module.GetSystem<FFluxPrimeAnimationSystem>()->CreatePresentationRelocator(UnbatchedStats);

		const double UnbatchedStartSec = FPlatformTime::Seconds();
		for (int32 k = 0; k < KillCount; ++k)
		{
			StandaloneRelocator(0, InstanceCount - 1 - k, k);
		}
		const double UnbatchedRelocateEndSec = FPlatformTime::Seconds();
		UnbatchedFixture.World->SendAllEndOfFrameUpdates();
		const double UnbatchedEndSec = FPlatformTime::Seconds();

		TestEqual(TEXT("Unbatched 50-kill baseline relocates 50 rows"), UnbatchedStats->RelocatedRowCount, static_cast<int64>(KillCount));
		TestEqual(TEXT("Unbatched 50-kill baseline invokes MarkRenderStateDirty 50 times"),
			UnbatchedStats->MarkRenderStateDirtyCallCount, static_cast<int64>(KillCount));

		FAnimationRelocationFixture BatchedFixture(true, false, 1, InstanceCount, true);
		auto* Animation = BatchedFixture.Module.GetSystem<FFluxPrimeAnimationSystem>();
		auto* Compact = BatchedFixture.Module.GetSystem<FFluxPrimeCrowdsCompactSystem>();
		for (int32 Row = 0; Row < KillCount; ++Row)
		{
			BatchedFixture.Remove(Row, 0);
		}

		const double BatchedStartSec = FPlatformTime::Seconds();
		Compact->ExecuteSystem(0.0f, BatchedFixture.Stores);
		const double BatchedCompactEndSec = FPlatformTime::Seconds();
		BatchedFixture.World->SendAllEndOfFrameUpdates();
		const double BatchedEndSec = FPlatformTime::Seconds();

		const FFluxPrimePresentationRelocatorStats BatchedStats = Animation->GetLastRelocatorStats();
		TestEqual(TEXT("Coalesced 50-kill compaction leaves 50 survivors"),
			BatchedFixture.Stores[0].GetActiveEntityCount(), static_cast<int16>(InstanceCount - KillCount));
		TestEqual(TEXT("Coalesced 50-kill compaction relocates 50 rows"),
			BatchedStats.RelocatedRowCount, static_cast<int64>(KillCount));
		TestEqual(TEXT("Coalesced 50-kill compaction reduces MarkRenderStateDirty calls to 1"),
			BatchedStats.MarkRenderStateDirtyCallCount, static_cast<int64>(1));
		TestEqual(TEXT("Coalesced 50-kill compaction flushes exactly 1 batch"),
			BatchedStats.BatchFlushCount, static_cast<int64>(1));

		for (int32 Row = 0; Row < InstanceCount - KillCount; ++Row)
		{
			const int32 Id = BatchedFixture.Buffer<FFluxPrimeWrapperInt16>(TAG_RelocationId, 0)[Row].ValueInt16;
			for (int32 Field = 0; Field < FluxPrimeCustomDataLayout::TotalCustomDataFloatCount; ++Field)
			{
				TestEqual(TEXT("Coalesced 50-kill survivor retains all eight custom floats"),
					BatchedFixture.Components[0]->PerInstanceSMCustomData[Row * FluxPrimeCustomDataLayout::TotalCustomDataFloatCount + Field],
					static_cast<float>(Id * 100 + Field) + 0.25f);
			}
		}

		UE_LOG(LogFluxPrime, Display,
			TEXT("[CARD-20 Multi-Kill 50x1] MarkRenderStateDirty calls: %lld -> %lld | Relocate/Compact: %.3f us -> %.3f us | SendAllEndOfFrameUpdates: %.3f us -> %.3f us"),
			UnbatchedStats->MarkRenderStateDirtyCallCount,
			BatchedStats.MarkRenderStateDirtyCallCount,
			(UnbatchedRelocateEndSec - UnbatchedStartSec) * 1e6,
			(BatchedCompactEndSec - BatchedStartSec) * 1e6,
			(UnbatchedEndSec - UnbatchedRelocateEndSec) * 1e6,
			(BatchedEndSec - BatchedCompactEndSec) * 1e6);
	}

	// 2. Multi-archetype coalescing: single dirty archetype, both dirty archetypes, zero-kill, and tail-only kill.
	{
		FAnimationRelocationFixture F(true, false, 2, 100, true);
		auto* Animation = F.Module.GetSystem<FFluxPrimeAnimationSystem>();
		auto* Compact = F.Module.GetSystem<FFluxPrimeCrowdsCompactSystem>();

		// 2a. Zero kills -> 0 MarkRenderStateDirty calls.
		Compact->ExecuteSystem(0.0f, F.Stores);
		FFluxPrimePresentationRelocatorStats Stats = Animation->GetLastRelocatorStats();
		TestEqual(TEXT("Zero-kill frame relocates 0 rows"), Stats.RelocatedRowCount, static_cast<int64>(0));
		TestEqual(TEXT("Zero-kill frame triggers 0 MarkRenderStateDirty calls"), Stats.MarkRenderStateDirtyCallCount, static_cast<int64>(0));
		TestEqual(TEXT("Zero-kill frame completes 1 batch flush"), Stats.BatchFlushCount, static_cast<int64>(1));

		// 2b. Tail-only kill (index == lastIndex) -> 0 swaps, 0 dirty calls.
		F.Remove(99, 0);
		Compact->ExecuteSystem(0.0f, F.Stores);
		Stats = Animation->GetLastRelocatorStats();
		TestEqual(TEXT("Tail-only kill leaves 99 active rows"), F.Stores[0].GetActiveEntityCount(), static_cast<int16>(99));
		TestEqual(TEXT("Tail-only kill relocates 0 rows"), Stats.RelocatedRowCount, static_cast<int64>(0));
		TestEqual(TEXT("Tail-only kill triggers 0 MarkRenderStateDirty calls"), Stats.MarkRenderStateDirtyCallCount, static_cast<int64>(0));

		// 2c. Only Archetype 0 has kills (10 kills) -> exactly 1 dirty call (Archetype 1 untouched).
		for (int32 Row = 0; Row < 10; ++Row)
		{
			F.Remove(Row, 0);
		}
		Compact->ExecuteSystem(0.0f, F.Stores);
		Stats = Animation->GetLastRelocatorStats();
		TestEqual(TEXT("Single-archetype 10-kill relocates 10 rows"), Stats.RelocatedRowCount, static_cast<int64>(10));
		TestEqual(TEXT("Single-archetype 10-kill triggers exactly 1 dirty call"), Stats.MarkRenderStateDirtyCallCount, static_cast<int64>(1));

		// 2d. Both archetypes have simultaneous kills (25 + 25 = 50 kills) -> exactly +2 dirty calls.
		const int64 PrevRelocated = Stats.RelocatedRowCount;
		const int64 PrevDirty = Stats.MarkRenderStateDirtyCallCount;
		const int64 PrevFlushes = Stats.BatchFlushCount;
		const uint32 Before[] = {F.Stores[0].GetCompactionGeneration(), F.Stores[1].GetCompactionGeneration()};
		for (int32 Row = 0; Row < 25; ++Row)
		{
			F.Remove(Row, 0);
			F.Remove(Row, 1);
		}
		Compact->ExecuteSystem(0.0f, F.Stores);
		Stats = Animation->GetLastRelocatorStats();
		TestEqual(TEXT("Two-archetype 50-kill relocates 50 additional rows"),
			Stats.RelocatedRowCount - PrevRelocated, static_cast<int64>(50));
		TestEqual(TEXT("Two dirty archetypes share one batch flush"), Stats.BatchFlushCount - PrevFlushes, int64(1));
		TestEqual(TEXT("Two-archetype 50-kill triggers one dirty call per archetype (+2 total)"),
			Stats.MarkRenderStateDirtyCallCount - PrevDirty, static_cast<int64>(2));
		for (int32 Arch = 0; Arch < 2; ++Arch)
		{
			TestEqual(TEXT("Each archetype records only its own swaps"), F.Stores[Arch].GetCompactionGeneration(), Before[Arch] + 25u);
			for (int32 Row = 0; Row < F.Stores[Arch].GetActiveEntityCount(); ++Row)
			{
				const int32 Id = F.Buffer<FFluxPrimeWrapperInt16>(TAG_RelocationId, Arch)[Row].ValueInt16;
				for (int32 Field = 0; Field < FluxPrimeCustomDataLayout::TotalCustomDataFloatCount; ++Field)
				{
					TestEqual(TEXT("Multi-archetype survivor retains exact VAT custom data"),
						F.Components[Arch]->PerInstanceSMCustomData[Row * FluxPrimeCustomDataLayout::TotalCustomDataFloatCount + Field],
						static_cast<float>(Arch * 10000 + Id * 100 + Field) + 0.25f);
				}
			}
		}
	}

	// 3. Standalone backwards compatibility, nested/stray batch sentinels, and legacy relocator tolerance.
	{
		FAnimationRelocationFixture F(true, false, 1, 8, false);
		TSharedPtr<FFluxPrimePresentationRelocatorStats> Stats = MakeShared<FFluxPrimePresentationRelocatorStats>();
		TFunction<void(int32, int32, int32)> Relocator =
			F.Module.GetSystem<FFluxPrimeAnimationSystem>()->CreatePresentationRelocator(Stats);

		// Stray End without Begin is a no-op.
		Relocator(INDEX_NONE, FluxPrimeRelocatorBatch::End, 0);
		TestEqual(TEXT("Stray End does not flush"), Stats->BatchFlushCount, static_cast<int64>(0));
		TestEqual(TEXT("Stray End does not mark dirty"), Stats->MarkRenderStateDirtyCallCount, static_cast<int64>(0));

		// Invalid/self calls outside batch mark 0 dirty calls.
		Relocator(0, 3, 3);
		Relocator(0, -1, 0);
		Relocator(99, 0, 1);
		Relocator(INDEX_NONE, 0, 0);
		TestEqual(TEXT("Invalid standalone calls relocate 0 rows"), Stats->RelocatedRowCount, static_cast<int64>(0));
		TestEqual(TEXT("Invalid standalone calls trigger 0 dirty calls"), Stats->MarkRenderStateDirtyCallCount, static_cast<int64>(0));

		// Valid standalone call marks dirty immediately.
		Relocator(0, 7, 0);
		TestEqual(TEXT("Standalone call relocates 1 row"), Stats->RelocatedRowCount, static_cast<int64>(1));
		TestEqual(TEXT("Standalone call marks dirty immediately"), Stats->MarkRenderStateDirtyCallCount, static_cast<int64>(1));

		// Nested Begin/End flushes only on outermost End.
		Relocator(INDEX_NONE, FluxPrimeRelocatorBatch::Begin, 0);
		Relocator(INDEX_NONE, FluxPrimeRelocatorBatch::Begin, 0);
		Relocator(0, 6, 1);
		Relocator(0, 5, 2);
		Relocator(INDEX_NONE, FluxPrimeRelocatorBatch::End, 0);
		TestEqual(TEXT("Inner End does not flush dirty state yet"), Stats->MarkRenderStateDirtyCallCount, static_cast<int64>(1));
		Relocator(INDEX_NONE, FluxPrimeRelocatorBatch::End, 0);
		TestEqual(TEXT("Outermost End flushes coalesced dirty state once"), Stats->MarkRenderStateDirtyCallCount, static_cast<int64>(2));
		TestEqual(TEXT("Outermost End records 1 batch flush"), Stats->BatchFlushCount, static_cast<int64>(1));

		// Un-updated relocator safely ignores INDEX_NONE sentinels.
		int32 LegacyMoves = 0;
		auto* Compact = F.Module.GetSystem<FFluxPrimeCrowdsCompactSystem>();
		Compact->RelocatePresentation = [&LegacyMoves](int32 Archetype, int32 Source, int32 Destination)
		{
			if (Source == Destination || Archetype < 0) return;
			++LegacyMoves;
		};
		F.Remove(0, 0);
		F.Remove(1, 0);
		Compact->ExecuteSystem(0.0f, F.Stores);
		TestEqual(TEXT("Legacy relocator ignores INDEX_NONE sentinels and receives valid swaps"), LegacyMoves, 2);
	}

	// 4. FInstancedStruct copy safety preserves coalescing without raw AnimationSystem pointers.
	{
		FAnimationRelocationFixture F(true, false, 1, 20, false);
		auto* Animation = F.Module.GetSystem<FFluxPrimeAnimationSystem>();
		FInstancedStruct CopiedCompact = FInstancedStruct::Make(*F.Module.GetSystem<FFluxPrimeCrowdsCompactSystem>());
		for (int32 Row = 0; Row < 10; ++Row)
		{
			F.Remove(Row, 0);
		}
		CopiedCompact.GetMutable<FFluxPrimeCrowdsCompactSystem>().ExecuteSystem(0.0f, F.Stores);
		const FFluxPrimePresentationRelocatorStats Stats = Animation->GetLastRelocatorStats();
		TestEqual(TEXT("Copied compact fragment relocates 10 rows"), Stats.RelocatedRowCount, static_cast<int64>(10));
		TestEqual(TEXT("Copied compact fragment coalesces dirty calls to 1"), Stats.MarkRenderStateDirtyCallCount, static_cast<int64>(1));
		for (int32 Row = 0; Row < 10; ++Row)
		{
			const int32 Id = F.Buffer<FFluxPrimeWrapperInt16>(TAG_RelocationId, 0)[Row].ValueInt16;
			for (int32 Field = 0; Field < FluxPrimeCustomDataLayout::TotalCustomDataFloatCount; ++Field)
			{
				TestEqual(TEXT("Copied compact fragment preserves survivor VAT custom data"),
					F.Components[0]->PerInstanceSMCustomData[Row * FluxPrimeCustomDataLayout::TotalCustomDataFloatCount + Field],
					static_cast<float>(Id * 100 + Field) + 0.25f);
			}
		}
	}

	// 5. CollectGarbage weak-pointer safety during an open batch and post-teardown.
	{
		TSharedPtr<FFluxPrimePresentationRelocatorStats> Stats = MakeShared<FFluxPrimePresentationRelocatorStats>();
		TFunction<void(int32, int32, int32)> Detached;
		{
			FAnimationRelocationFixture F(true, false, 1, 5, false);
			Detached = F.Module.GetSystem<FFluxPrimeAnimationSystem>()->CreatePresentationRelocator(Stats);
			Detached(INDEX_NONE, FluxPrimeRelocatorBatch::Begin, 0);
			Detached(0, 4, 0);
			TestEqual(TEXT("Open batch defers MarkRenderStateDirty prior to End"), Stats->MarkRenderStateDirtyCallCount, static_cast<int64>(0));
		}
		CollectGarbage(RF_NoFlags);
		Detached(INDEX_NONE, FluxPrimeRelocatorBatch::End, 0);
		TestEqual(TEXT("Expired weak component skipped cleanly on End after GC"), Stats->MarkRenderStateDirtyCallCount, static_cast<int64>(0));
		TestEqual(TEXT("End after GC still closes the batch cleanly"), Stats->BatchFlushCount, static_cast<int64>(1));

		Detached(INDEX_NONE, FluxPrimeRelocatorBatch::Begin, 0);
		Detached(0, 3, 1);
		Detached(INDEX_NONE, FluxPrimeRelocatorBatch::End, 0);
		TestEqual(TEXT("Post-GC batch does not relocate expired weak components"), Stats->RelocatedRowCount, static_cast<int64>(1));
		TestEqual(TEXT("Post-GC batch triggers 0 dirty calls"), Stats->MarkRenderStateDirtyCallCount, static_cast<int64>(0));
	}

	return true;
}
#endif
