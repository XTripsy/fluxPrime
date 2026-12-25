#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Modules/FluxPrimeSystemsModule.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "FluxPrimePolymorphicNotifyAbilityTestTypes.h"
#include "NativeGameplayTags.h"
#include "UObject/CoreRedirects.h"
#include "UObject/UnrealType.h"
#include <type_traits>

static_assert(std::is_same_v<FFluxCrowdsAnimationNotify, FFluxPrimeAnimationNotify>,
	"FFluxCrowdsAnimationNotify alias must resolve to FFluxPrimeAnimationNotify");
static_assert(std::is_same_v<FFluxCrowdsRuntimeAnimationNotify, FFluxPrimeRuntimeAnimationNotify>,
	"FFluxCrowdsRuntimeAnimationNotify alias must resolve to FFluxPrimeRuntimeAnimationNotify");
static_assert(std::is_same_v<FFluxPrimeCrowdsAnimationMapping, FFluxPrimeAnimationMapping>,
	"FFluxPrimeCrowdsAnimationMapping alias must resolve to FFluxPrimeAnimationMapping");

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
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingActiveClip, "FluxPrime.Tests.AnimationMapping.ActiveClipIndex");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingCycle, "FluxPrime.Tests.AnimationMapping.Cycle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingRestartSerial, "FluxPrime.Tests.AnimationMapping.RestartSerial");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingPendingSample, "FluxPrime.Tests.AnimationMapping.PendingSample");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingNotifyCosmetic, "FluxPrime.Tests.AnimationMapping.NotifyCosmetic");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingNotifyGameplay, "FluxPrime.Tests.AnimationMapping.NotifyGameplay");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AnimationMappingCounter, "FluxPrime.Tests.AnimationMapping.Counter");

namespace
{
UFluxPrimeAnimationData* MakeBakedAnimation(UObject* Outer = GetTransientPackage())
{
	UFluxPrimeAnimationData* Animation = NewObject<UFluxPrimeAnimationData>(Outer);
	Animation->SampleRate = 30.0f;
	Animation->NumFrames = 31;
	FAnimToTextureAnimInfo& WalkBake = Animation->Animations.AddDefaulted_GetRef();
	WalkBake.StartFrame = 0;
	WalkBake.EndFrame = 10;
	FAnimToTextureAnimInfo& AttackBake = Animation->Animations.AddDefaulted_GetRef();
	AttackBake.StartFrame = 20;
	AttackBake.EndFrame = 30;
	return Animation;
}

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

		UFluxPrimeAnimationData* Animation = MakeBakedAnimation();
		Animation->DataAnimations.SetNum(2);

		FFluxPrimeAnimationDefinition& Walk = Animation->DataAnimations[0];
		Walk.StateTag = TAG_AnimationMappingWalk;
		Walk.AnimationForceNotify = true;
		FFluxPrimeAnimationVariant& WalkVariant = Walk.Variants.AddDefaulted_GetRef();
		WalkVariant.AnimationIndex = 0;
		WalkVariant.AnimationStartFrame = 0;
		WalkVariant.AnimationEndFrame = 10;
		FFluxPrimeAnimationNotify& WalkNotify = WalkVariant.Notifies.AddDefaulted_GetRef();
		WalkNotify.AnimationNotifyTag = TAG_AnimationMappingNotify;
		WalkNotify.AnimationNotifyFrame = 5;
		if (DuplicateNotify)
		{
			FFluxPrimeAnimationNotify& SecondNotify = WalkVariant.Notifies.AddDefaulted_GetRef();
			SecondNotify.AnimationNotifyTag = TAG_AnimationMappingNotify;
			SecondNotify.AnimationNotifyFrame = 5;
		}

		FFluxPrimeAnimationDefinition& Attack = Animation->DataAnimations[1];
		Attack.StateTag = MissingState ? TAG_AnimationMappingMissing : TAG_AnimationMappingAttack;
		FFluxPrimeAnimationVariant& AttackVariant = Attack.Variants.AddDefaulted_GetRef();
		AttackVariant.AnimationIndex = 1;
		AttackVariant.AnimationStartFrame = 20;
		AttackVariant.AnimationEndFrame = 30;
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

struct FTableInitFixture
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

	void AddBuffer(FFluxPrimeDataConfig& Config, FGameplayTag Tag, UScriptStruct* Type)
	{
		Config.EntityDataTag = Tag;
		Config.ExpectedStructType = Type;
		Stores[0].AddBuffer(Tag, Type, Type->GetStructureSize(), 1);
	}

	void SetupBuffersAndAnimation(bool bIncludeNotify, FGameplayTag AttackTag)
	{
		Stores.SetNum(1);
		Stores[0].SetTotalEntityCount(1);
		Stores[0].SetActiveEntityCount(1);

		auto& Config = Property<FAnimationSystemDataTagConfig>(System.StaticStruct(), &System, TEXT("DataTagConfig"));
		AddBuffer(Config.EntityDataIdConfig, TAG_AnimationMappingId, FFluxPrimeWrapperInt16::StaticStruct());
		AddBuffer(Config.EntityDataStateConfig, TAG_AnimationMappingState, FFluxPrimeWrapperInt8::StaticStruct());
		AddBuffer(Config.EntityDataAnimStateConfig, TAG_AnimationMappingAnimState, FFluxPrimeWrapperInt8::StaticStruct());
		AddBuffer(Config.EntityDataStartTimeAnimConfig, TAG_AnimationMappingStart, FFluxPrimeWrapperFloat::StaticStruct());
		AddBuffer(Config.EntityDataPreviousFrameAnimConfig, TAG_AnimationMappingFrame, FFluxPrimeWrapperFloat::StaticStruct());
		AddBuffer(Config.EntityDataCellIdConfig, TAG_AnimationMappingCell, FFluxPrimeWrapperInt32::StaticStruct());
		AddBuffer(Config.EntityDataTargetLocationConfig, TAG_AnimationMappingTarget, TBaseStructure<FVector>::Get());
		AddBuffer(Config.EntityDataRequestAnimationNotifyConfig, TAG_AnimationMappingRequest, FFluxPrimeWrapperInt32::StaticStruct());

		auto& Grid = Property<FFluxPrimeSpatialGridSystem>(System.StaticStruct(), &System, TEXT("SpatialGridSystem"));
		auto& GridConfig = Property<FSpatialGridSystemDataTagConfig>(Grid.StaticStruct(), &Grid, TEXT("DataTagConfig"));
		GridConfig.EntityDataLocationConfig.EntityDataTag = TAG_AnimationMappingTarget;
		GridConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		GridConfig.EntityDataCellIdConfig.EntityDataTag = TAG_AnimationMappingCell;
		GridConfig.EntityDataCellIdConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();

		Components.Add(NewObject<UInstancedStaticMeshComponent>());
		Components[0]->SetNumCustomDataFloats(6);
		Components[0]->AddInstance(FTransform::Identity);

		UFluxPrimeAnimationData* Animation = MakeBakedAnimation();
		Animation->DataAnimations.SetNum(2);

		FFluxPrimeAnimationDefinition& Walk = Animation->DataAnimations[0];
		Walk.StateTag = TAG_AnimationMappingWalk;
		Walk.AnimationForceNotify = true;
		FFluxPrimeAnimationVariant& WalkVariant = Walk.Variants.AddDefaulted_GetRef();
		WalkVariant.AnimationIndex = 0;
		WalkVariant.AnimationStartFrame = 0;
		WalkVariant.AnimationEndFrame = 10;
		if (bIncludeNotify)
		{
			FFluxPrimeAnimationNotify& WalkNotify = WalkVariant.Notifies.AddDefaulted_GetRef();
			WalkNotify.AnimationNotifyTag = TAG_AnimationMappingNotify;
			WalkNotify.AnimationNotifyFrame = 5;
		}

		FFluxPrimeAnimationDefinition& Attack = Animation->DataAnimations[1];
		Attack.StateTag = AttackTag;
		FFluxPrimeAnimationVariant& AttackVariant = Attack.Variants.AddDefaulted_GetRef();
		AttackVariant.AnimationIndex = 1;
		AttackVariant.AnimationStartFrame = 20;
		AttackVariant.AnimationEndFrame = 30;
		Animations.Add(Animation);
	}

	~FTableInitFixture()
	{
		World->DestroyWorld(false);
	}
};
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
	resolved.Add(MakeBakedAnimation(outer));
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
	}

	{
		AddExpectedError(TEXT("is not registered"), EAutomationExpectedErrorFlags::Contains, 1);
		FAnimationMappingFixture Fixture(true);
		TestFalse(TEXT("An unregistered state tag invalidates the animation system"), Fixture.System.IsAllDataValid);
	}

	{
		FFluxPrimeAnimationSystem LimitSystem;
		TArray<TObjectPtr<UFluxPrimeAnimationData>> LimitResolved;
		LimitResolved.Add(MakeBakedAnimation(outer));
		AddExpectedError(TEXT("exceeds the int8 runtime carrier limit"), EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("A global table above the int8 limit is rejected"),
			LimitSystem.InitializeAnimationMapping(LimitResolved, FluxPrimeMaxGlobalStateCount + 1));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationMappingTableInitTest, "FluxPrime.High.AnimationMappingTableInit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAnimationMappingTableInitTest::RunTest(const FString& Parameters)
{
	// Verify core StructRedirects in DefaultfluxPrime.ini map old struct names to renamed core structs.
	{
		const FCoreRedirectObjectName NotifyRedirect = FCoreRedirects::GetRedirectedName(
			ECoreRedirectFlags::Type_Struct,
			FCoreRedirectObjectName(TEXT("/Script/fluxPrime.FluxCrowdsAnimationNotify")));
		TestEqual(TEXT("StructRedirect maps FluxCrowdsAnimationNotify"),
			NotifyRedirect.ToString(), FString(TEXT("/Script/fluxPrime.FluxPrimeAnimationNotify")));

		const FCoreRedirectObjectName RuntimeNotifyRedirect = FCoreRedirects::GetRedirectedName(
			ECoreRedirectFlags::Type_Struct,
			FCoreRedirectObjectName(TEXT("/Script/fluxPrime.FluxCrowdsRuntimeAnimationNotify")));
		TestEqual(TEXT("StructRedirect maps FluxCrowdsRuntimeAnimationNotify"),
			RuntimeNotifyRedirect.ToString(), FString(TEXT("/Script/fluxPrime.FluxPrimeRuntimeAnimationNotify")));

		const FCoreRedirectObjectName MappingRedirect = FCoreRedirects::GetRedirectedName(
			ECoreRedirectFlags::Type_Struct,
			FCoreRedirectObjectName(TEXT("/Script/fluxPrime.FluxPrimeCrowdsAnimationMapping")));
		TestEqual(TEXT("StructRedirect maps FluxPrimeCrowdsAnimationMapping"),
			MappingRedirect.ToString(), FString(TEXT("/Script/fluxPrime.FluxPrimeAnimationMapping")));
	}

	// Table-based init with zero TFunction captures triggers notify using table index.
	{
		FTableInitFixture Fixture;
		Fixture.SetupBuffersAndAnimation(true, TAG_AnimationMappingAttack);

		FFluxPrimeGlobalStateTable StateTable;
		StateTable.RegisterState(TAG_AnimationMappingId);       // 0 (hole)
		StateTable.RegisterState(TAG_AnimationMappingState);    // 1 (hole)
		StateTable.RegisterState(TAG_AnimationMappingWalk);     // 2
		StateTable.RegisterState(TAG_AnimationMappingAnimState);// 3 (hole)
		StateTable.RegisterState(TAG_AnimationMappingStart);    // 4 (hole)
		StateTable.RegisterState(TAG_AnimationMappingAttack);   // 5

		FFluxPrimeGlobalNotifyTable NotifyTable;
		NotifyTable.RegisterNotify(TAG_AnimationMappingFrame);  // 0 (unused)
		const int32 ExpectedNotifyID = NotifyTable.RegisterNotify(TAG_AnimationMappingNotify); // 1

		FFluxPrimeAnimationSystemsContext Context;
		Context.world = Fixture.World;
		Context.componentsISMC = &Fixture.Components;
		Context.resolvedAnimationData = &Fixture.Animations;
		Context.dataStores = &Fixture.Stores;
		Context.GlobalStateTags = StateTable.View();
		Context.GlobalNotifyTags = NotifyTable.View();
		// Intentionally leave getStateID, getNotifyID, and globalStateCount unset.

		Fixture.System.Initialized(Context);
		TestTrue(TEXT("Table-based Initialized succeeds with unset TFunction resolvers"), Fixture.System.IsAllDataValid);

		const auto& Mapping = Fixture.System.GetRuntimeAnimationMapping()[0];
		TestEqual(TEXT("Table mapping sized to GlobalStateTags"), Mapping.AnimationStart.Num(), StateTable.Num());
		TestTrue(TEXT("Walk state id 2 is valid"), Mapping.AnimationStateValid[2]);
		TestTrue(TEXT("Attack state id 5 is valid"), Mapping.AnimationStateValid[5]);
		TestFalse(TEXT("Unauthored slot 0 stays a hole"), Mapping.AnimationStateValid[0]);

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
		TestEqual(TEXT("Table-compiled notify fires with table notify ID"), Request[0].ValueInt32, ExpectedNotifyID);
	}

	// Table-based init with empty GlobalNotifyTags succeeds when no notifies are authored.
	{
		FTableInitFixture Fixture;
		Fixture.SetupBuffersAndAnimation(false, TAG_AnimationMappingAttack);

		FFluxPrimeGlobalStateTable StateTable;
		StateTable.RegisterState(TAG_AnimationMappingWalk);
		StateTable.RegisterState(TAG_AnimationMappingAttack);

		FFluxPrimeAnimationSystemsContext Context;
		Context.world = Fixture.World;
		Context.componentsISMC = &Fixture.Components;
		Context.resolvedAnimationData = &Fixture.Animations;
		Context.dataStores = &Fixture.Stores;
		Context.GlobalStateTags = StateTable.View();

		Fixture.System.Initialized(Context);
		TestTrue(TEXT("Profile without notifies initializes cleanly with empty GlobalNotifyTags"), Fixture.System.IsAllDataValid);
	}

	// Table-based init rejects unregistered notify tag.
	{
		FTableInitFixture Fixture;
		Fixture.SetupBuffersAndAnimation(true, TAG_AnimationMappingAttack);

		FFluxPrimeGlobalStateTable StateTable;
		StateTable.RegisterState(TAG_AnimationMappingWalk);
		StateTable.RegisterState(TAG_AnimationMappingAttack);

		FFluxPrimeAnimationSystemsContext Context;
		Context.world = Fixture.World;
		Context.componentsISMC = &Fixture.Components;
		Context.resolvedAnimationData = &Fixture.Animations;
		Context.dataStores = &Fixture.Stores;
		Context.GlobalStateTags = StateTable.View();

		AddExpectedError(TEXT("is not registered"), EAutomationExpectedErrorFlags::Contains, 1);
		Fixture.System.Initialized(Context);
		TestFalse(TEXT("Unregistered notify tag invalidates table-initialized animation system"), Fixture.System.IsAllDataValid);
	}

	// Empty GlobalStateTags with unset TFunction resolvers fails gracefully without crashing.
	{
		FTableInitFixture Fixture;
		Fixture.SetupBuffersAndAnimation(false, TAG_AnimationMappingAttack);

		FFluxPrimeAnimationSystemsContext Context;
		Context.world = Fixture.World;
		Context.componentsISMC = &Fixture.Components;
		Context.resolvedAnimationData = &Fixture.Animations;
		Context.dataStores = &Fixture.Stores;

		AddExpectedError(TEXT("global state table is empty"), EAutomationExpectedErrorFlags::Contains, 1);
		Fixture.System.Initialized(Context);
		TestFalse(TEXT("Empty GlobalStateTags without legacy resolvers sets IsAllDataValid false"), Fixture.System.IsAllDataValid);
	}

	// Direct InitializeAnimationMapping overload with FFluxPrimeGlobalStateTable & FFluxPrimeGlobalNotifyTable.
	{
		FFluxPrimeAnimationSystem TableSystem;
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Resolved;
		Resolved.Add(MakeBakedAnimation(GetTransientPackage()));

		FFluxPrimeGlobalStateTable StateTable;
		StateTable.RegisterState(TAG_AnimationMappingWalk);
		FFluxPrimeGlobalNotifyTable NotifyTable;

		TestTrue(TEXT("Direct table InitializeAnimationMapping succeeds"),
			TableSystem.InitializeAnimationMapping(Resolved, StateTable, NotifyTable));
		TestEqual(TEXT("Direct table mapping matches StateTable.Num()"),
			TableSystem.GetRuntimeAnimationMapping()[0].AnimationStart.Num(), 1);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeClipSelectionSamplerTest, "FluxPrime.High.AnimationClipSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeClipSelectionSamplerTest::RunTest(const FString& Parameters)
{
	UFluxPrimeAnimationData* Animation = NewObject<UFluxPrimeAnimationData>(GetTransientPackage());
	Animation->SampleRate = 30.0f;
	Animation->NumFrames = 200;

	// Deliberately unequal clip durations to prove entry draws are weight-driven without duration bias.
	auto AddBake = [Animation](int32 Start, int32 End)
	{
		FAnimToTextureAnimInfo& Info = Animation->Animations.AddDefaulted_GetRef();
		Info.StartFrame = Start;
		Info.EndFrame = End;
	};
	AddBake(0, 9);     // 10 frames (clip 0)
	AddBake(10, 109);  // 100 frames (clip 1)
	AddBake(110, 111); // 2 frames (clip 2)

	auto AddVariant = [Animation](FFluxPrimeAnimationDefinition& Def, int32 BakeIdx, float Weight)
	{
		FFluxPrimeAnimationVariant& Variant = Def.Variants.AddDefaulted_GetRef();
		Variant.AnimationIndex = BakeIdx;
		Variant.AnimationStartFrame = Animation->Animations[BakeIdx].StartFrame;
		Variant.AnimationEndFrame = Animation->Animations[BakeIdx].EndFrame;
		Variant.Weight = Weight;
	};

	// State 0 (Walk): single clip -> zero RNG, no alias table.
	Animation->DataAnimations.SetNum(3);
	Animation->DataAnimations[0].StateTag = TAG_AnimationMappingWalk;
	AddVariant(Animation->DataAnimations[0], 0, 1.0f);

	// State 1 (Attack): equal weights (3 clips, weight 2.5f) -> direct multiply-high, no alias table.
	Animation->DataAnimations[1].StateTag = TAG_AnimationMappingAttack;
	AddVariant(Animation->DataAnimations[1], 0, 2.5f);
	AddVariant(Animation->DataAnimations[1], 1, 2.5f);
	AddVariant(Animation->DataAnimations[1], 2, 2.5f);

	// State 2 (Missing reused as weighted state): unequal weights (1 : 3 : 6) with unequal durations (10f : 100f : 2f).
	Animation->DataAnimations[2].StateTag = TAG_AnimationMappingMissing;
	AddVariant(Animation->DataAnimations[2], 0, 1.0f);
	AddVariant(Animation->DataAnimations[2], 1, 3.0f);
	AddVariant(Animation->DataAnimations[2], 2, 6.0f);

	FFluxPrimeGlobalStateTable StateTable;
	const int32 SingleState = StateTable.RegisterState(TAG_AnimationMappingWalk);
	const int32 UniformState = StateTable.RegisterState(TAG_AnimationMappingAttack);
	const int32 WeightedState = StateTable.RegisterState(TAG_AnimationMappingMissing);
	const int32 HoleState = StateTable.RegisterState(TAG_AnimationMappingId);
	FFluxPrimeGlobalNotifyTable NotifyTable;

	TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
	Data.Add(Animation);

	FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable Compiled;
	const FFluxPrimeAnimationNotifyCompileResult CompileResult =
		FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable.View(), NotifyTable.View(), Compiled);
	if (!TestTrue(TEXT("Weighted + uniform + single states compile"), CompileResult.bSuccess))
	{
		return false;
	}

	const auto& SingleRange = Compiled.Table.StateClipRanges[SingleState];
	const auto& UniformRange = Compiled.Table.StateClipRanges[UniformState];
	const auto& WeightedRange = Compiled.Table.StateClipRanges[WeightedState];
	TestEqual(TEXT("Single-clip state needs no alias table"), SingleRange.SamplerOffset, static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("Equal-weight state needs no alias table"), UniformRange.SamplerOffset, static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("Weighted state owns sampler slice at offset 0"), WeightedRange.SamplerOffset, 0);
	TestEqual(TEXT("Only weighted state allocates alias entries"), Compiled.FlatSamplers.Num(), 3);

	// Single-clip fast path always returns Range.Start.
	for (uint32 Serial = 0; Serial < 32; ++Serial)
	{
		TestEqual(TEXT("Single clip always returns Start"),
			FluxPrimeAnimationNotifyCompile::SelectClip(Compiled, 1234u, 0, Serial * 17u, SingleState, Serial),
			SingleRange.Start);
	}

	// Uniform fast path: deterministic replay, uniform distribution, legal consecutive repeats.
	{
		constexpr int32 Draws = 12000;
		int32 Counts[3] = { 0, 0, 0 };
		int32 ConsecutiveRepeats = 0;
		int32 Previous = INDEX_NONE;
		for (int32 Draw = 0; Draw < Draws; ++Draw)
		{
			const int32 Clip = FluxPrimeAnimationNotifyCompile::SelectClip(
				Compiled, 0xCAFEBABEu, 0, 77u, UniformState, static_cast<uint32>(Draw));
			const int32 Replay = FluxPrimeAnimationNotifyCompile::SelectClip(
				Compiled, 0xCAFEBABEu, 0, 77u, UniformState, static_cast<uint32>(Draw));
			if (!TestEqual(TEXT("Uniform draw replays deterministically"), Clip, Replay)) return false;
			const int32 Ordinal = Clip - UniformRange.Start;
			if (!TestTrue(TEXT("Uniform ordinal in bounds"), Ordinal >= 0 && Ordinal < 3)) return false;
			++Counts[Ordinal];
			if (Clip == Previous) ++ConsecutiveRepeats;
			Previous = Clip;
		}
		for (int32 Ordinal = 0; Ordinal < 3; ++Ordinal)
		{
			const double Ratio = static_cast<double>(Counts[Ordinal]) / Draws;
			TestTrue(*FString::Printf(TEXT("Uniform clip %d ratio %.4f near 0.3333"), Ordinal, Ratio),
				FMath::Abs(Ratio - (1.0 / 3.0)) < 0.02);
		}
		TestTrue(TEXT("Consecutive repeats are legal on uniform draws"), ConsecutiveRepeats > 0);
	}

	// Weighted alias path: deterministic replay & exact weight ratio (10% / 30% / 60%), unaffected by duration (10f / 100f / 2f).
	{
		constexpr int32 Draws = 20000;
		int32 Counts[3] = { 0, 0, 0 };
		int32 ConsecutiveRepeats = 0;
		int32 Previous = INDEX_NONE;
		for (int32 Draw = 0; Draw < Draws; ++Draw)
		{
			const int32 Clip = FluxPrimeAnimationNotifyCompile::SelectClip(
				Compiled, 42u, 0, static_cast<uint32>(Draw), WeightedState, 0u);
			const int32 Replay = FluxPrimeAnimationNotifyCompile::SelectClip(
				Compiled, 42u, 0, static_cast<uint32>(Draw), WeightedState, 0u);
			if (!TestEqual(TEXT("Weighted draw replays deterministically"), Clip, Replay)) return false;
			const int32 Ordinal = Clip - WeightedRange.Start;
			if (!TestTrue(TEXT("Weighted ordinal in bounds"), Ordinal >= 0 && Ordinal < 3)) return false;
			++Counts[Ordinal];
			if (Clip == Previous) ++ConsecutiveRepeats;
			Previous = Clip;
		}
		const double Expected[3] = { 0.10, 0.30, 0.60 };
		for (int32 Ordinal = 0; Ordinal < 3; ++Ordinal)
		{
			const double Ratio = static_cast<double>(Counts[Ordinal]) / Draws;
			TestTrue(*FString::Printf(TEXT("Weighted clip %d ratio %.4f matches %.2f without duration bias"),
				Ordinal, Ratio, Expected[Ordinal]),
				FMath::Abs(Ratio - Expected[Ordinal]) < 0.015);
		}
		TestTrue(TEXT("Consecutive repeats are legal on weighted draws"), ConsecutiveRepeats > 0);
	}

	// Hole and out-of-bounds guards return INDEX_NONE.
	TestEqual(TEXT("Hole slot returns INDEX_NONE"),
		FluxPrimeAnimationNotifyCompile::SelectClip(Compiled, 1u, 0, 1u, HoleState, 0u), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("Negative archetype returns INDEX_NONE"),
		FluxPrimeAnimationNotifyCompile::SelectClip(Compiled, 1u, -1, 1u, WeightedState, 0u), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("Out-of-range state returns INDEX_NONE"),
		FluxPrimeAnimationNotifyCompile::SelectClip(Compiled, 1u, 0, 1u, 99, 0u), static_cast<int32>(INDEX_NONE));

	// Table-only compile adapter strips dangling SamplerOffset when FlatSamplers is discarded.
	{
		FFluxPrimeRuntimeAnimationNotifyTable TableOnly;
		const FFluxPrimeAnimationNotifyCompileResult TableOnlyResult =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable.View(), NotifyTable.View(), TableOnly);
		TestTrue(TEXT("Table-only compile succeeds for weighted asset"), TableOnlyResult.bSuccess);
		TestEqual(TEXT("Table-only adapter resets weighted SamplerOffset to INDEX_NONE"),
			TableOnly.StateClipRanges[WeightedState].SamplerOffset, static_cast<int32>(INDEX_NONE));
	}

	// Invalid weights fail compile atomically with empty FlatSamplers.
	{
		Animation->DataAnimations[2].Variants[1].Weight = 0.0f;
		const FFluxPrimeAnimationNotifyCompileResult InvalidResult =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable.View(), NotifyTable.View(), Compiled);
		TestFalse(TEXT("Zero weight fails compile"), InvalidResult.bSuccess);
		TestTrue(TEXT("Failed compile clears FlatSamplers"), Compiled.FlatSamplers.IsEmpty());
		TestTrue(TEXT("Failed compile clears FlatClips"), Compiled.Table.FlatClips.IsEmpty());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeClipSelectionRuntimeAndPolicyTest,
	"FluxPrime.High.AnimationSelectionAndSystemsModule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeClipSelectionRuntimeAndPolicyTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world created"), World))
	{
		return false;
	}

	auto BuildMultiVariantAnim = [](bool bRerollWalk, bool bAddGameplayAttack, bool bInconsistentGameplay)
	{
		UFluxPrimeAnimationData* Anim = NewObject<UFluxPrimeAnimationData>(GetTransientPackage());
		Anim->SampleRate = 30.0f;
		Anim->NumFrames = 100;
		auto AddBake = [Anim](int32 S, int32 E)
		{
			FAnimToTextureAnimInfo& Info = Anim->Animations.AddDefaulted_GetRef();
			Info.StartFrame = S;
			Info.EndFrame = E;
		};
		AddBake(0, 19);   // 0
		AddBake(20, 49);  // 1
		AddBake(50, 79);  // 2

		Anim->DataAnimations.SetNum(bAddGameplayAttack ? 2 : 1);
		{
			FFluxPrimeAnimationDefinition& Walk = Anim->DataAnimations[0];
			Walk.StateTag = TAG_AnimationMappingWalk;
			Walk.AnimationForceNotify = true;
			Walk.bRerollOnLoop = bRerollWalk;
			Walk.Variants.SetNum(2);
			Walk.Variants[0].AnimationIndex = 0;
			Walk.Variants[0].AnimationStartFrame = 0;
			Walk.Variants[0].AnimationEndFrame = 19;
			Walk.Variants[0].Notifies.Add({ TAG_AnimationMappingNotifyCosmetic, 5 });
			Walk.Variants[1].AnimationIndex = 1;
			Walk.Variants[1].AnimationStartFrame = 20;
			Walk.Variants[1].AnimationEndFrame = 49;
		}
		if (bAddGameplayAttack)
		{
			FFluxPrimeAnimationDefinition& Attack = Anim->DataAnimations[1];
			Attack.StateTag = TAG_AnimationMappingAttack;
			Attack.AnimationForceNotify = true;
			Attack.Variants.SetNum(2);
			Attack.Variants[0].AnimationIndex = 1;
			Attack.Variants[0].AnimationStartFrame = 20;
			Attack.Variants[0].AnimationEndFrame = 49;
			Attack.Variants[0].Notifies.Add({ TAG_AnimationMappingNotifyGameplay, 25 });
			Attack.Variants[1].AnimationIndex = 2;
			Attack.Variants[1].AnimationStartFrame = 50;
			Attack.Variants[1].AnimationEndFrame = 79;
			if (!bInconsistentGameplay)
			{
				Attack.Variants[1].Notifies.Add({ TAG_AnimationMappingNotifyGameplay, 55 });
			}
		}
		return Anim;
	};

	FFluxPrimeGlobalStateTable StateTable;
	const int32 HoleStateId = StateTable.RegisterState(TAG_AnimationMappingMissing); // 0 (hole)
	const int32 WalkStateId = StateTable.RegisterState(TAG_AnimationMappingWalk);    // 1
	const int32 AttackStateId = StateTable.RegisterState(TAG_AnimationMappingAttack);// 2

	FFluxPrimeGlobalNotifyTable NotifyTable;
	const int32 CosmeticNotifyId = NotifyTable.RegisterNotify(TAG_AnimationMappingNotifyCosmetic);
	const int32 GameplayNotifyId = NotifyTable.RegisterNotify(TAG_AnimationMappingNotifyGameplay);

	auto MakeStore = [](int32 ProfileTier)
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		Stores.SetNum(1);
		Stores[0].SetTotalEntityCount(2);
		Stores[0].SetActiveEntityCount(2);
		Stores[0].AddBuffer(TAG_AnimationMappingId, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), 2);
		Stores[0].AddBuffer(TAG_AnimationMappingState, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), 2);
		Stores[0].AddBuffer(TAG_AnimationMappingAnimState, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), 2);
		Stores[0].AddBuffer(TAG_AnimationMappingStart, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 2);
		Stores[0].AddBuffer(TAG_AnimationMappingFrame, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 2);
		Stores[0].AddBuffer(TAG_AnimationMappingCell, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 2);
		Stores[0].AddBuffer(TAG_AnimationMappingTarget, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);
		Stores[0].AddBuffer(TAG_AnimationMappingRequest, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 2);
		Stores[0].AddBuffer(TAG_AnimationMappingCounter, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 2);
		if (ProfileTier >= 1)
		{
			Stores[0].AddBuffer(TAG_AnimationMappingActiveClip, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 2);
			auto* Clips = reinterpret_cast<FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_AnimationMappingActiveClip)));
			Clips[0].ValueInt32 = INDEX_NONE;
			Clips[1].ValueInt32 = INDEX_NONE;
		}
		if (ProfileTier >= 2)
		{
			Stores[0].AddBuffer(TAG_AnimationMappingCycle, FFluxPrimeWrapperUint32::StaticStruct(), sizeof(FFluxPrimeWrapperUint32), 2);
		}
		if (ProfileTier >= 3)
		{
			Stores[0].AddBuffer(TAG_AnimationMappingRestartSerial, FFluxPrimeWrapperUint32::StaticStruct(), sizeof(FFluxPrimeWrapperUint32), 2);
			Stores[0].AddBuffer(TAG_AnimationMappingPendingSample, FFluxPrimePendingAnimationSample::StaticStruct(), sizeof(FFluxPrimePendingAnimationSample), 2);
		}
		return Stores;
	};

	auto ConfigureAnimSystem = [](FFluxPrimeAnimationSystem& Sys, int32 ProfileTier)
	{
		auto& Config = *FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("DataTagConfig"))
			->ContainerPtrToValuePtr<FAnimationSystemDataTagConfig>(&Sys);
		Config.EntityDataIdConfig = { TAG_AnimationMappingId, FFluxPrimeWrapperInt16::StaticStruct() };
		Config.EntityDataStateConfig = { TAG_AnimationMappingState, FFluxPrimeWrapperInt8::StaticStruct() };
		Config.EntityDataAnimStateConfig = { TAG_AnimationMappingAnimState, FFluxPrimeWrapperInt8::StaticStruct() };
		Config.EntityDataStartTimeAnimConfig = { TAG_AnimationMappingStart, FFluxPrimeWrapperFloat::StaticStruct() };
		Config.EntityDataPreviousFrameAnimConfig = { TAG_AnimationMappingFrame, FFluxPrimeWrapperFloat::StaticStruct() };
		Config.EntityDataCellIdConfig = { TAG_AnimationMappingCell, FFluxPrimeWrapperInt32::StaticStruct() };
		Config.EntityDataTargetLocationConfig = { TAG_AnimationMappingTarget, TBaseStructure<FVector>::Get() };
		Config.EntityDataRequestAnimationNotifyConfig = { TAG_AnimationMappingRequest, FFluxPrimeWrapperInt32::StaticStruct() };
		if (ProfileTier >= 1)
		{
			FFluxPrimeAnimationRowConfig& Row = Config.PlaybackRows.AddDefaulted_GetRef();
			Row.ActiveClipIndex.EntityDataTag = TAG_AnimationMappingActiveClip;
			if (ProfileTier >= 2) Row.Cycle.EntityDataTag = TAG_AnimationMappingCycle;
			if (ProfileTier >= 3)
			{
				Row.RestartSerial.EntityDataTag = TAG_AnimationMappingRestartSerial;
				Row.PendingSample.EntityDataTag = TAG_AnimationMappingPendingSample;
			}
		}

		auto& Grid = *FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("SpatialGridSystem"))
			->ContainerPtrToValuePtr<FFluxPrimeSpatialGridSystem>(&Sys);
		auto& GridConfig = *FindFProperty<FStructProperty>(FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("DataTagConfig"))
			->ContainerPtrToValuePtr<FSpatialGridSystemDataTagConfig>(&Grid);
		GridConfig.EntityDataLocationConfig = { TAG_AnimationMappingTarget, TBaseStructure<FVector>::Get() };
		GridConfig.EntityDataCellIdConfig = { TAG_AnimationMappingCell, FFluxPrimeWrapperInt32::StaticStruct() };
	};

	FFluxPrimeSystemFacts ValidFacts;
	{
		FFluxPrimeTagFact CosServer{ TAG_AnimationMappingNotifyCosmetic, TEXT("Test"), TEXT("NotifyFragments[0]"), EFluxPrimeConfigRole::Server };
		FFluxPrimeTagFact CosClient{ TAG_AnimationMappingNotifyCosmetic, TEXT("Test"), TEXT("NotifyFragments[0]"), EFluxPrimeConfigRole::Client };
		FFluxPrimeTagFact GameServer{ TAG_AnimationMappingNotifyGameplay, TEXT("Test"), TEXT("NotifyFragments[1]"), EFluxPrimeConfigRole::Server };
		ValidFacts.CosmeticNotifyTags.Add(CosServer);
		ValidFacts.CosmeticNotifyTags.Add(CosClient);
		ValidFacts.GameplayNotifyTags.Add(GameServer);
	}

	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;
	Components.Add(NewObject<UInstancedStaticMeshComponent>(GetTransientPackage()));
	Components[0]->SetNumCustomDataFloats(6);
	Components[0]->AddInstance(FTransform::Identity);
	Components[0]->AddInstance(FTransform::Identity);

	// 1. Asset-level Profile A/B/C & FNotifyRoles enforcement.
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores = MakeStore(3);
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Anims{ BuildMultiVariantAnim(false, false, false) };
		FFluxPrimeAnimationSystemsContext Ctx;
		Ctx.world = World;
		Ctx.componentsISMC = &Components;
		Ctx.resolvedAnimationData = &Anims;
		Ctx.dataStores = &Stores;
		Ctx.GlobalStateTags = StateTable.View();
		Ctx.GlobalNotifyTags = NotifyTable.View();
		Ctx.notifyFacts = ValidFacts;

		// Multi-variant state without PlaybackRows fails closed.
		{
			FFluxPrimeAnimationSystem Sys;
			ConfigureAnimSystem(Sys, 0);
			AddExpectedError(TEXT("requires Profile A/B/C playback bindings"), EAutomationExpectedErrorFlags::Contains, 1);
			Sys.Initialized(Ctx);
			TestFalse(TEXT("Variants.Num() > 1 rejected without Profile A"), Sys.IsAllDataValid);
		}

		// Multi-variant cosmetic state without reroll passes on Profile A (4 B/row)!
		{
			FFluxPrimeAnimationSystem Sys;
			ConfigureAnimSystem(Sys, 1);
			Sys.Initialized(Ctx);
			TestTrue(TEXT("Variants.Num() > 1 cosmetic passes on Profile A"), Sys.IsAllDataValid);
			const auto* WalkRange = Sys.FindRange(0, WalkStateId);
			TestNotNull(TEXT("Walk range found"), WalkRange);
			if (WalkRange)
			{
				TestTrue(TEXT("Walk classified Cosmetic"),
					WalkRange->AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Cosmetic);
			}
		}

		// bRerollOnLoop == true with Variants.Num() > 1 fails on Profile A (no Cycle), passes on Profile B!
		Anims[0] = BuildMultiVariantAnim(true, false, false);
		{
			FFluxPrimeAnimationSystem SysA;
			ConfigureAnimSystem(SysA, 1);
			AddExpectedError(TEXT("loop reroll requires Profile B/C Cycle binding"), EAutomationExpectedErrorFlags::Contains, 1);
			SysA.Initialized(Ctx);
			TestFalse(TEXT("bRerollOnLoop rejected on Profile A without Cycle"), SysA.IsAllDataValid);

			FFluxPrimeAnimationSystem SysB;
			ConfigureAnimSystem(SysB, 2);
			SysB.Initialized(Ctx);
			TestTrue(TEXT("bRerollOnLoop cosmetic passes on Profile B"), SysB.IsAllDataValid);
		}

		// Inconsistent gameplay events across variants classify Unknown and fail closed.
		Anims[0] = BuildMultiVariantAnim(false, true, true);
		{
			FFluxPrimeAnimationSystem SysC;
			ConfigureAnimSystem(SysC, 3);
			AddExpectedError(TEXT("inconsistent gameplay events"), EAutomationExpectedErrorFlags::Contains, 1);
			SysC.Initialized(Ctx);
			TestFalse(TEXT("Inconsistent gameplay events across variants rejected"), SysC.IsAllDataValid);
		}

		// Consistent networked gameplay state rejected without Profile C + replicatedPlayback, passes with both.
		Anims[0] = BuildMultiVariantAnim(false, true, false);
		Ctx.networked = true;
		{
			FFluxPrimeAnimationSystem SysB;
			ConfigureAnimSystem(SysB, 2);
			Ctx.replicatedPlayback = true;
			AddExpectedError(TEXT("requires Profile C replicated gameplay playback"), EAutomationExpectedErrorFlags::Contains, 1);
			SysB.Initialized(Ctx);
			TestFalse(TEXT("Networked gameplay multi-variant rejected on Profile B"), SysB.IsAllDataValid);

			FFluxPrimeAnimationSystem SysC;
			ConfigureAnimSystem(SysC, 3);
			Ctx.replicatedPlayback = true;
			SysC.Initialized(Ctx);
			TestTrue(TEXT("Networked gameplay multi-variant passes on Profile C with replicatedPlayback"), SysC.IsAllDataValid);
			TestTrue(TEXT("UsesReplicatedPlayback is true"), SysC.UsesReplicatedPlayback());
		}
	}

	// 2. First entry (invalid AnimState = -1), hole state, equal-state restart, and 6-float blend slots.
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores = MakeStore(1); // Profile A!
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Anims{ BuildMultiVariantAnim(false, false, false) };
		FFluxPrimeAnimationSystem Sys;
		ConfigureAnimSystem(Sys, 1);

		FFluxPrimeAnimationSystemsContext Ctx;
		Ctx.world = World;
		Ctx.componentsISMC = &Components;
		Ctx.resolvedAnimationData = &Anims;
		Ctx.dataStores = &Stores;
		Ctx.GlobalStateTags = StateTable.View();
		Ctx.GlobalNotifyTags = NotifyTable.View();
		Ctx.notifyFacts = ValidFacts;
		Ctx.sessionSeed = 777u;
		Sys.Initialized(Ctx);
		if (!TestTrue(TEXT("Profile A runtime system initialized"), Sys.IsAllDataValid))
		{
			World->DestroyWorld(false);
			return false;
		}

		auto* Ids = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_AnimationMappingId)));
		auto* States = reinterpret_cast<FFluxPrimeWrapperInt8*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_AnimationMappingState)));
		auto* AnimStates = reinterpret_cast<FFluxPrimeWrapperInt8*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_AnimationMappingAnimState)));
		auto* Starts = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_AnimationMappingStart)));
		auto* Cursors = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_AnimationMappingFrame)));
		auto* Clips = reinterpret_cast<FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_AnimationMappingActiveClip)));

		Ids[0].ValueInt16 = 10;
		States[0].ValueInt8 = static_cast<int8>(WalkStateId);
		AnimStates[0].ValueInt8 = static_cast<int8>(INDEX_NONE); // Invalid prior AnimState!
		Cursors[0].ValueFloat = -1.0f;
		Clips[0].ValueInt32 = INDEX_NONE;

		Ids[1].ValueInt16 = 11;
		States[1].ValueInt8 = static_cast<int8>(HoleStateId); // Unauthored hole!
		AnimStates[1].ValueInt8 = static_cast<int8>(WalkStateId);
		Cursors[1].ValueFloat = 5.0f;
		Clips[1].ValueInt32 = 0;

		World->TimeSeconds = 4.0f;
		Sys.ExecuteSystem(0.016f, Stores);

		const auto* WalkRange = Sys.FindRange(0, WalkStateId);
		const int32 FirstClip = Clips[0].ValueInt32;
		TestTrue(TEXT("First entry selects a valid Walk clip even with invalid prior AnimState"),
			WalkRange && FirstClip >= WalkRange->Start && FirstClip < WalkRange->Start + WalkRange->Count);
		TestEqual(TEXT("First entry updates AnimState"), AnimStates[0].ValueInt8, static_cast<int8>(WalkStateId));
		TestTrue(TEXT("First entry sets Start = 4.0"), FMath::IsNearlyEqual(Starts[0].ValueFloat, 4.0f));
		const auto& ClipObj = Sys.GetRuntimeNotifyTable().FlatClips[FirstClip];
		// First entry mirrors incoming clip into both blend sides (0..2 and 3..5).
		TestEqual(TEXT("First entry mirrors outgoing start time"), Components[0]->PerInstanceSMCustomData[0], 4.0f);
		TestEqual(TEXT("First entry mirrors outgoing start frame"), Components[0]->PerInstanceSMCustomData[1], static_cast<float>(ClipObj.StartFrame));
		TestEqual(TEXT("First entry mirrors outgoing end frame"), Components[0]->PerInstanceSMCustomData[2], static_cast<float>(ClipObj.EndFrame));
		TestEqual(TEXT("First entry writes incoming start time"), Components[0]->PerInstanceSMCustomData[3], 4.0f);
		TestEqual(TEXT("First entry writes incoming start frame"), Components[0]->PerInstanceSMCustomData[4], static_cast<float>(ClipObj.StartFrame));
		TestEqual(TEXT("First entry writes incoming end frame"), Components[0]->PerInstanceSMCustomData[5], static_cast<float>(ClipObj.EndFrame));

		// Hole row cleared cleanly without dereferencing.
		TestEqual(TEXT("Hole state clears ActiveClipIndex"), Clips[1].ValueInt32, static_cast<int32>(INDEX_NONE));
		TestTrue(TEXT("Hole state sets cursor to -1"), FMath::IsNearlyEqual(Cursors[1].ValueFloat, -1.0f));

		// Equal-state restart (Cursor = -1.0f) blends outgoing (Start = 4.0) -> incoming (Start = 5.5).
		Cursors[0].ValueFloat = -1.0f;
		World->TimeSeconds = 5.5f;
		Sys.ExecuteSystem(0.016f, Stores);
		TestEqual(TEXT("Equal-state restart preserves outgoing start time in slot 0"), Components[0]->PerInstanceSMCustomData[0], 4.0f);
		TestEqual(TEXT("Equal-state restart writes new incoming start time in slot 3"), Components[0]->PerInstanceSMCustomData[3], 5.5f);
	}

	// 3. Client UpdateReplicatedAnimation: holding pose, sample switch, and half-frame drift correction.
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores = MakeStore(3);
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Anims{ BuildMultiVariantAnim(false, true, false) };
		FFluxPrimeAnimationSystem ClientSys;
		ConfigureAnimSystem(ClientSys, 3);

		FFluxPrimeAnimationSystemsContext Ctx;
		Ctx.world = World;
		Ctx.componentsISMC = &Components;
		Ctx.resolvedAnimationData = &Anims;
		Ctx.dataStores = &Stores;
		Ctx.GlobalStateTags = StateTable.View();
		Ctx.GlobalNotifyTags = NotifyTable.View();
		Ctx.notifyFacts = ValidFacts;
		Ctx.hasAuthority = false;
		Ctx.networked = true;
		Ctx.replicatedPlayback = true;
		ClientSys.Initialized(Ctx);
		if (!TestTrue(TEXT("Client Profile C system initialized"), ClientSys.IsAllDataValid))
		{
			World->DestroyWorld(false);
			return false;
		}

		FFluxPrimeAnimationSystem::FPlaybackBuffers Bound;
		TestTrue(TEXT("BindReplicatedPlayback succeeds for matching client authority and StateID"),
			ClientSys.BindReplicatedPlayback(Stores[0], 0, Stores[0].GetDataID(TAG_AnimationMappingState), false, Bound));

		auto* States = reinterpret_cast<FFluxPrimeWrapperInt8*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_AnimationMappingState)));
		States[0].ValueInt8 = static_cast<int8>(AttackStateId);
		Bound.AnimStates[0].ValueInt8 = static_cast<int8>(AttackStateId);
		Bound.Cursors[0].ValueFloat = -1.0f;
		Bound.Clips[0].ValueInt32 = INDEX_NONE;
		Bound.Pending[0] = {};

		// No sample yet -> writes stationary holding pose (0..5 zeroed, Cursor == HoldingPose).
		World->TimeSeconds = 10.0f;
		ClientSys.ExecuteSystem(0.016f, Stores);
		TestEqual(TEXT("Client holds pose until gameplay sample arrives"),
			Bound.Cursors[0].ValueFloat, FFluxPrimeAnimationSystem::FPlaybackBuffers::HoldingPose);
		TestEqual(TEXT("Holding pose zeroes incoming start frame"), Components[0]->PerInstanceSMCustomData[4], 0.0f);

		// Deliver authoritative gameplay sample (Attack variant 1).
		const auto* AttackRange = ClientSys.FindRange(0, AttackStateId);
		const int32 Variant1Clip = AttackRange->Start + 1;
		Bound.Pending[0] = { Variant1Clip, 42u, 9.8f };
		World->TimeSeconds = 10.1f;
		ClientSys.ExecuteSystem(0.016f, Stores);
		TestEqual(TEXT("Client adopts authoritative clip"), Bound.Clips[0].ValueInt32, Variant1Clip);
		TestEqual(TEXT("Client adopts authoritative serial"), Bound.Serials[0].ValueUint32, 42u);
		TestTrue(TEXT("Client sets rebased Start = 9.8"), FMath::IsNearlyEqual(Bound.Starts[0].ValueFloat, 9.8f));
		TestTrue(TEXT("Client consumes pending sample"), Bound.Pending[0].ClipIndex == INDEX_NONE);

		// Drift > half-frame (0.5/30 = 0.0166s): 0.05s drift updates slot 3 while keeping outgoing slot 0 intact!
		const float OutgoingSlot0BeforeDrift = Components[0]->PerInstanceSMCustomData[0];
		Bound.Pending[0] = { Variant1Clip, 42u, 9.75f };
		World->TimeSeconds = 10.2f;
		ClientSys.ExecuteSystem(0.016f, Stores);
		TestTrue(TEXT("Large drift updates Start to 9.75"), FMath::IsNearlyEqual(Bound.Starts[0].ValueFloat, 9.75f));
		TestTrue(TEXT("Large drift updates ISMC slot 3"), FMath::IsNearlyEqual(Components[0]->PerInstanceSMCustomData[3], 9.75f));
		TestEqual(TEXT("Clock correction preserves outgoing blend slot 0"),
			Components[0]->PerInstanceSMCustomData[0], OutgoingSlot0BeforeDrift);
	}

	// 4. Generic FFluxPrimeSystemsModule wires aggregated NotifyFacts + bHasAuthority into AnimationSystem (Profile B).
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores = MakeStore(2); // Profile B!
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Anims{ BuildMultiVariantAnim(true, false, false) };

		UFluxPrimeSystemsConfiguration* SysConfig = NewObject<UFluxPrimeSystemsConfiguration>(GetTransientPackage());
		{
			FInstancedStruct AnimFrag = FInstancedStruct::Make<FFluxPrimeAnimationSystem>();
			auto& AnimSys = AnimFrag.GetMutable<FFluxPrimeAnimationSystem>();
			AnimSys.AvailableOnLocalServer = true;
			ConfigureAnimSystem(AnimSys, 2);
			SysConfig->SystemFragments.Add(MoveTemp(AnimFrag));
		}
		{
			FInstancedStruct NotifySysFrag = FInstancedStruct::Make<FFluxPrimeAnimationNotifySystem>();
			auto& NotifySys = NotifySysFrag.GetMutable<FFluxPrimeAnimationNotifySystem>();
			NotifySys.AvailableOnLocalServer = true;
			FInstancedStruct CosFrag = FInstancedStruct::Make<FFluxPrimeTestCustomNotify>();
			auto& CosNotify = CosFrag.GetMutable<FFluxPrimeTestCustomNotify>();
			CosNotify.SetNotifyTagForTest(TAG_AnimationMappingNotifyCosmetic);
			CosNotify.PolicyOverride = EFluxPrimeAnimationAuthorityPolicy::Cosmetic;
			CosNotify.RequestNotifyConfig = { TAG_AnimationMappingRequest, FFluxPrimeWrapperInt32::StaticStruct() };
			CosNotify.CounterConfig = { TAG_AnimationMappingCounter, FFluxPrimeWrapperInt32::StaticStruct() };
			NotifySys.AddNotifyFragment(MoveTemp(CosFrag));
			SysConfig->SystemFragments.Add(MoveTemp(NotifySysFrag));
		}

		FFluxPrimeSystemsModule Module;
		Module.SetSystemsConfiguration(SysConfig);

		FFluxPrimeSystemInitContext SysCtx;
		SysCtx.World = World;
		SysCtx.DataStores = &Stores;
		SysCtx.Components = &Components;
		SysCtx.ResolvedAnimationData = &Anims;
		SysCtx.GlobalStateTags = StateTable.View();
		SysCtx.GlobalNotifyTags = NotifyTable.View();
		SysCtx.bHasAuthority = true;
		SysCtx.SessionSeed = 99u;

		Module.InitializeSystems(SysCtx);
		TestTrue(TEXT("Generic FFluxPrimeSystemsModule initializes Profile B with aggregated NotifyFacts"),
			Module.IsAllDataValid && !Module.HasFailedSystemInit());
		const FFluxPrimeAnimationSystem* RegAnim = Module.GetSystem<FFluxPrimeAnimationSystem>();
		if (TestNotNull(TEXT("Registered AnimationSystem present"), RegAnim))
		{
			const auto* WalkRange = RegAnim->FindRange(0, WalkStateId);
			TestTrue(TEXT("Aggregated NotifyFacts classified Walk as Cosmetic for bRerollOnLoop"),
				WalkRange && WalkRange->AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Cosmetic);
		}
	}

	World->DestroyWorld(false);
	return true;
}
#endif
