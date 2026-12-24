#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Modules/FluxPrimeSystemsModule.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "Generics/Systems/Ability/FluxPrimeAbilitySystem.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationNotifySystem.h"
#include "FluxPrimePolymorphicNotifyAbilityTestTypes.h"
#include "NativeGameplayTags.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNARequestNotify, "FluxPrime.Test.PolyNA.RequestNotify");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNAAltRequestNotify, "FluxPrime.Test.PolyNA.AltRequestNotify");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNACounterA, "FluxPrime.Test.PolyNA.CounterA");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNACounterB, "FluxPrime.Test.PolyNA.CounterB");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNANotifyAlpha, "FluxPrime.Test.PolyNA.Notify.Alpha");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNANotifyBeta, "FluxPrime.Test.PolyNA.Notify.Beta");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNANotifyUnregistered, "FluxPrime.Test.PolyNA.Notify.Unregistered");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNALoc, "FluxPrime.Test.PolyNA.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNARot, "FluxPrime.Test.PolyNA.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNARequestAbility, "FluxPrime.Test.PolyNA.RequestAbility");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNAAlive, "FluxPrime.Test.PolyNA.Alive");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNAAbilitySlash, "FluxPrime.Test.PolyNA.Ability.Slash");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNAAbilityNova, "FluxPrime.Test.PolyNA.Ability.Nova");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNAAbilityUnmatched, "FluxPrime.Test.PolyNA.Ability.Unmatched");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNAConsumerExtra, "FluxPrime.Test.PolyNA.ConsumerExtra");

namespace
{
FFluxPrimeDataConfig MakePolyNADataConfig(const FGameplayTag Tag, UScriptStruct* StructType)
{
	FFluxPrimeDataConfig Config;
	Config.EntityDataTag = Tag;
	Config.ExpectedStructType = StructType;
	return Config;
}

template<typename T>
T* AddPolyNABuffer(FFluxPrimeArchetypeDataStore& Store, const FGameplayTag Tag, UScriptStruct* StructType, const int32 Capacity)
{
	if (!Store.AddBuffer(Tag, StructType, sizeof(T), Capacity))
	{
		return nullptr;
	}
	return reinterpret_cast<T*>(Store.GetRawBufferData(Store.GetDataID(Tag)));
}

UWorld* CreatePolyNATestWorld()
{
	return UWorld::CreateWorld(EWorldType::Game, false);
}

void DestroyPolyNATestWorld(UWorld* World)
{
	if (World)
	{
		World->DestroyWorld(false);
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePolymorphicNotifyTest,
	"FluxPrime.Core.PolymorphicNotify.GenericDispatchFastSkipAndRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimePolymorphicNotifyTest::RunTest(const FString& Parameters)
{
	// 1. Verify NotifyFragments BaseStruct metadata was corrected to FluxPrimeNotifyBase.
	const FArrayProperty* NotifyFragmentsProp = FindFProperty<FArrayProperty>(
		FFluxPrimeBaseAnimationNotifySystem::StaticStruct(), TEXT("NotifyFragments"));
	TestNotNull(TEXT("NotifyFragments property exists on FFluxPrimeBaseAnimationNotifySystem"), NotifyFragmentsProp);
	if (NotifyFragmentsProp)
	{
#if WITH_EDITORONLY_DATA
		TestEqual(TEXT("NotifyFragments BaseStruct metadata references FluxPrimeNotifyBase"),
			NotifyFragmentsProp->GetMetaData(TEXT("BaseStruct")), FString(TEXT("FluxPrimeNotifyBase")));
#endif
	}

	// 2. RegisterNotifyGeneric rejects invalid and non-FFluxPrimeNotifyBase structs.
	{
		FFluxPrimeTestNotifySystemInspector Inspector;
		FInstancedStruct EmptyFragment;
		FInstancedStruct WrongFragment;
		WrongFragment.InitializeAs<FFluxPrimeWrapperInt32>();

		TestEqual(TEXT("RegisterNotifyGeneric rejects empty FInstancedStruct"),
			Inspector.AddGenericNotifyExecutor(EmptyFragment), INDEX_NONE);
		TestEqual(TEXT("RegisterNotifyGeneric rejects non-FFluxPrimeNotifyBase struct"),
			Inspector.AddGenericNotifyExecutor(WrongFragment), INDEX_NONE);
		TestEqual(TEXT("Rejected notifies leave executor list empty"), Inspector.GetRegisteredNotifyCount(), 0);
	}

	// 3. Build 2-archetype DataStores and verify polymorphic dispatch, fast-skip, and INDEX_NONE rejection.
	UWorld* TestWorld = CreatePolyNATestWorld();
	TestNotNull(TEXT("Test world created"), TestWorld);

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(2);

	FFluxPrimeWrapperInt32* Req0 = nullptr;
	FFluxPrimeWrapperInt32* AltReq0 = nullptr;
	FFluxPrimeWrapperInt32* CounterA0 = nullptr;
	FFluxPrimeWrapperInt32* CounterB0 = nullptr;
	FFluxPrimeWrapperInt32* Req1 = nullptr;
	FFluxPrimeWrapperInt32* AltReq1 = nullptr;
	FFluxPrimeWrapperInt32* CounterA1 = nullptr;
	FFluxPrimeWrapperInt32* CounterB1 = nullptr;

	for (int32 StoreIdx = 0; StoreIdx < 2; ++StoreIdx)
	{
		Stores[StoreIdx].SetTotalEntityCount(3);
		Stores[StoreIdx].SetActiveEntityCount(3);
		auto* Req = AddPolyNABuffer<FFluxPrimeWrapperInt32>(Stores[StoreIdx], TagPolyNARequestNotify, FFluxPrimeWrapperInt32::StaticStruct(), 3);
		auto* AltReq = AddPolyNABuffer<FFluxPrimeWrapperInt32>(Stores[StoreIdx], TagPolyNAAltRequestNotify, FFluxPrimeWrapperInt32::StaticStruct(), 3);
		auto* CA = AddPolyNABuffer<FFluxPrimeWrapperInt32>(Stores[StoreIdx], TagPolyNACounterA, FFluxPrimeWrapperInt32::StaticStruct(), 3);
		auto* CB = AddPolyNABuffer<FFluxPrimeWrapperInt32>(Stores[StoreIdx], TagPolyNACounterB, FFluxPrimeWrapperInt32::StaticStruct(), 3);
		for (int32 Row = 0; Row < 3; ++Row)
		{
			Req[Row].ValueInt32 = INDEX_NONE;
			AltReq[Row].ValueInt32 = INDEX_NONE;
			CA[Row].ValueInt32 = 0;
			CB[Row].ValueInt32 = 0;
		}
		if (StoreIdx == 0)
		{
			Req0 = Req; AltReq0 = AltReq; CounterA0 = CA; CounterB0 = CB;
		}
		else
		{
			Req1 = Req; AltReq1 = AltReq; CounterA1 = CA; CounterB1 = CB;
		}
	}

	FFluxPrimeGlobalNotifyTable NotifyTable;
	const int32 AlphaID = NotifyTable.RegisterNotify(TagPolyNANotifyAlpha);
	const int32 BetaID = NotifyTable.RegisterNotify(TagPolyNANotifyBeta);
	TestEqual(TEXT("Alpha notify ID is 0"), AlphaID, 0);
	TestEqual(TEXT("Beta notify ID is 1"), BetaID, 1);

	// 3a. Shared request buffer fast-skip path: two custom notifies watching the same request buffer.
	{
		FFluxPrimeTestNotifySystemInspector NotifySystem;

		FInstancedStruct AlphaFrag;
		AlphaFrag.InitializeAs<FFluxPrimeTestCustomNotify>();
		auto& Alpha = AlphaFrag.GetMutable<FFluxPrimeTestCustomNotify>();
		Alpha.SetNotifyTagForTest(TagPolyNANotifyAlpha);
		Alpha.RequestNotifyConfig = MakePolyNADataConfig(TagPolyNARequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
		Alpha.CounterConfig = MakePolyNADataConfig(TagPolyNACounterA, FFluxPrimeWrapperInt32::StaticStruct());
		Alpha.IncrementAmount = 10;
		Alpha.bExposeRequestDataID = true;
		Alpha.DeclaredConsumerTag = TagPolyNAConsumerExtra;
		Alpha.bEmitTestDiagnostic = true;

		FInstancedStruct BetaFrag;
		BetaFrag.InitializeAs<FFluxPrimeTestCustomNotify>();
		auto& Beta = BetaFrag.GetMutable<FFluxPrimeTestCustomNotify>();
		Beta.SetNotifyTagForTest(TagPolyNANotifyBeta);
		Beta.RequestNotifyConfig = MakePolyNADataConfig(TagPolyNARequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
		Beta.CounterConfig = MakePolyNADataConfig(TagPolyNACounterB, FFluxPrimeWrapperInt32::StaticStruct());
		Beta.IncrementAmount = 5;
		Beta.bExposeRequestDataID = true;

		NotifySystem.AddNotifyFragment(MoveTemp(AlphaFrag));
		NotifySystem.AddNotifyFragment(MoveTemp(BetaFrag));

		// Check capability / validation forwarding.
		FFluxPrimeSystemFacts Facts;
		NotifySystem.GetConfigurationFacts(Facts);
		TestEqual(TEXT("NotifySystem publishes 2 consumed notify tag facts"), Facts.ConsumedNotifyTags.Num(), 2);

		TArray<FFluxPrimeDataConsumer> Consumers;
		NotifySystem.GetDataConsumers(Consumers);
		TestEqual(TEXT("NotifySystem forwards child notify GetDataConsumers"), Consumers.Num(), 1);

		FFluxPrimeConfigurationView View;
		TArray<FFluxPrimeConfigDiagnostic> Diagnostics;
		NotifySystem.ValidateConfiguration(View, Diagnostics);
		TestEqual(TEXT("NotifySystem forwards child notify ValidateConfiguration"), Diagnostics.Num(), 1);

		FFluxPrimeNotifyInitContext InitContext;
		InitContext.World = TestWorld;
		InitContext.DataStores = &Stores;
		InitContext.GlobalNotifyTags = NotifyTable.View();
		NotifySystem.Initialized(InitContext);

		TestTrue(TEXT("NotifySystem initialized validly"), NotifySystem.IsAllDataValid);
		TestEqual(TEXT("2 custom notifies registered"), NotifySystem.GetRegisteredNotifyCount(), 2);
		TestEqual(TEXT("0 failed notify inits"), NotifySystem.GetFailedNotifyInitCount(), 0);
		TestNotNull(TEXT("Shared request buffer fast-skip active for archetype 0"),
			NotifySystem.InspectSharedRequestNotify(Stores[0], 0));
		TestNotNull(TEXT("Shared request buffer fast-skip active for archetype 1"),
			NotifySystem.InspectSharedRequestNotify(Stores[1], 1));

		const auto* InitAlpha = NotifySystem.GetNotifyFragments()[0].GetPtr<FFluxPrimeTestCustomNotify>();
		const auto* InitBeta = NotifySystem.GetNotifyFragments()[1].GetPtr<FFluxPrimeTestCustomNotify>();
		TestTrue(TEXT("Alpha saw World during InitializeNotify"), InitAlpha && InitAlpha->bSawWorld);
		TestEqual(TEXT("Alpha resolved NotifyID"), InitAlpha ? InitAlpha->GetNotifyID() : INDEX_NONE, AlphaID);
		TestEqual(TEXT("Beta resolved NotifyID"), InitBeta ? InitBeta->GetNotifyID() : INDEX_NONE, BetaID);

		// Idle tick: all rows are INDEX_NONE -> zero ExecuteNotify virtual calls due to fast-skip!
		NotifySystem.ExecuteSystem(0.016f, Stores);
		TestEqual(TEXT("Idle tick skips Alpha virtual ExecuteNotify via fast-skip"), InitAlpha->ExecuteCallCount, 0);
		TestEqual(TEXT("Idle tick skips Beta virtual ExecuteNotify via fast-skip"), InitBeta->ExecuteCallCount, 0);

		// Fire Alpha on (Store 0, Row 1) and Beta on (Store 1, Row 2).
		Req0[1].ValueInt32 = AlphaID;
		Req1[2].ValueInt32 = BetaID;
		NotifySystem.ExecuteSystem(0.016f, Stores);

		TestEqual(TEXT("Alpha incremented Store 0 Row 1 counter"), CounterA0[1].ValueInt32, 10);
		TestEqual(TEXT("Alpha cleared Store 0 Row 1 request"), Req0[1].ValueInt32, INDEX_NONE);
		TestEqual(TEXT("Beta incremented Store 1 Row 2 counter"), CounterB1[2].ValueInt32, 5);
		TestEqual(TEXT("Beta cleared Store 1 Row 2 request"), Req1[2].ValueInt32, INDEX_NONE);
		TestEqual(TEXT("Alpha matched exactly once"), InitAlpha->MatchedCallCount, 1);
		TestEqual(TEXT("Beta matched exactly once"), InitBeta->MatchedCallCount, 1);
		TestEqual(TEXT("Only 2 active-request rows invoked ExecuteNotify across 6 entities"), InitAlpha->ExecuteCallCount, 2);
	}

	// 3b. Unregistered / empty NotifyTag rejection (NotifyID == INDEX_NONE) and non-notify fragment skipping.
	{
		FFluxPrimeTestNotifySystemInspector NotifySystem;

		FInstancedStruct UnregisteredFrag;
		UnregisteredFrag.InitializeAs<FFluxPrimeTestCustomNotify>();
		auto& Unregistered = UnregisteredFrag.GetMutable<FFluxPrimeTestCustomNotify>();
		Unregistered.SetNotifyTagForTest(TagPolyNANotifyUnregistered);
		Unregistered.RequestNotifyConfig = MakePolyNADataConfig(TagPolyNARequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
		Unregistered.CounterConfig = MakePolyNADataConfig(TagPolyNACounterA, FFluxPrimeWrapperInt32::StaticStruct());

		FInstancedStruct EmptyTagFrag;
		EmptyTagFrag.InitializeAs<FFluxPrimeTestCustomNotify>();
		auto& EmptyTag = EmptyTagFrag.GetMutable<FFluxPrimeTestCustomNotify>();
		EmptyTag.RequestNotifyConfig = MakePolyNADataConfig(TagPolyNARequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
		EmptyTag.CounterConfig = MakePolyNADataConfig(TagPolyNACounterB, FFluxPrimeWrapperInt32::StaticStruct());

		FInstancedStruct InvalidStructFrag;
		InvalidStructFrag.InitializeAs<FFluxPrimeWrapperInt32>();

		NotifySystem.AddNotifyFragment(MoveTemp(UnregisteredFrag));
		NotifySystem.AddNotifyFragment(MoveTemp(EmptyTagFrag));
		NotifySystem.AddNotifyFragment(MoveTemp(InvalidStructFrag));

		FFluxPrimeNotifyInitContext InitContext;
		InitContext.World = TestWorld;
		InitContext.DataStores = &Stores;
		InitContext.GlobalNotifyTags = NotifyTable.View();
		NotifySystem.Initialized(InitContext);

		TestEqual(TEXT("Only 2 notify-derived fragments registered; invalid struct skipped"),
			NotifySystem.GetRegisteredNotifyCount(), 2);
		TestEqual(TEXT("Both unregistered and empty-tag notifies counted as failed init"),
			NotifySystem.GetFailedNotifyInitCount(), 2);
		TestTrue(TEXT("HasFailedNotifyInit is true"), NotifySystem.HasFailedNotifyInit());

		const auto* UnregPtr = NotifySystem.GetNotifyFragments()[0].GetPtr<FFluxPrimeTestCustomNotify>();
		const auto* EmptyPtr = NotifySystem.GetNotifyFragments()[1].GetPtr<FFluxPrimeTestCustomNotify>();
		TestEqual(TEXT("Unregistered notify has NotifyID == INDEX_NONE"), UnregPtr->GetNotifyID(), INDEX_NONE);
		TestFalse(TEXT("Unregistered notify marked invalid"), UnregPtr->IsDataValid());
		TestEqual(TEXT("Empty-tag notify has NotifyID == INDEX_NONE"), EmptyPtr->GetNotifyID(), INDEX_NONE);
		TestFalse(TEXT("Empty-tag notify marked invalid"), EmptyPtr->IsDataValid());
		TestNull(TEXT("Failed notifies disable fast-skip safely"),
			NotifySystem.InspectSharedRequestNotify(Stores[0], 0));

		// Request buffers are INDEX_NONE; ExecuteSystem must reject both notifies without matching INDEX_NONE!
		CounterA0[0].ValueInt32 = 0;
		CounterB0[0].ValueInt32 = 0;
		NotifySystem.ExecuteSystem(0.016f, Stores);
		TestEqual(TEXT("Unregistered notify never executes on INDEX_NONE"), UnregPtr->ExecuteCallCount, 0);
		TestEqual(TEXT("Empty-tag notify never executes on INDEX_NONE"), EmptyPtr->ExecuteCallCount, 0);
		TestEqual(TEXT("CounterA untouched"), CounterA0[0].ValueInt32, 0);
		TestEqual(TEXT("CounterB untouched"), CounterB0[0].ValueInt32, 0);
	}

	// 3c. Fallback scan when GetRequestNotifyDataID returns INDEX_NONE or watches a different request buffer.
	{
		FFluxPrimeTestNotifySystemInspector NotifySystem;

		FInstancedStruct NoFastSkipFrag;
		NoFastSkipFrag.InitializeAs<FFluxPrimeTestCustomNotify>();
		auto& NoFastSkip = NoFastSkipFrag.GetMutable<FFluxPrimeTestCustomNotify>();
		NoFastSkip.SetNotifyTagForTest(TagPolyNANotifyAlpha);
		NoFastSkip.RequestNotifyConfig = MakePolyNADataConfig(TagPolyNAAltRequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
		NoFastSkip.CounterConfig = MakePolyNADataConfig(TagPolyNACounterA, FFluxPrimeWrapperInt32::StaticStruct());
		NoFastSkip.IncrementAmount = 3;
		NoFastSkip.bExposeRequestDataID = false;

		NotifySystem.AddNotifyFragment(MoveTemp(NoFastSkipFrag));

		FFluxPrimeNotifyInitContext InitContext;
		InitContext.World = TestWorld;
		InitContext.DataStores = &Stores;
		InitContext.GlobalNotifyTags = NotifyTable.View();
		NotifySystem.Initialized(InitContext);

		TestNull(TEXT("Notify without GetRequestNotifyDataID falls back cleanly to full scan"),
			NotifySystem.InspectSharedRequestNotify(Stores[0], 0));

		CounterA0[2].ValueInt32 = 0;
		AltReq0[2].ValueInt32 = AlphaID;
		NotifySystem.ExecuteSystem(0.016f, Stores);
		TestEqual(TEXT("Fallback-scan notify still executes and consumes matching request"), CounterA0[2].ValueInt32, 3);
		TestEqual(TEXT("Fallback-scan notify clears AltRequest"), AltReq0[2].ValueInt32, INDEX_NONE);

		// Null DataStores guard.
		AddExpectedError(TEXT("ANIMATION NOTIFY SYSTEM :: cannot initialize without DataStores"),
			EAutomationExpectedErrorFlags::Contains, 1);
		FFluxPrimeNotifyInitContext NullContext;
		NotifySystem.Initialized(NullContext);
		TestFalse(TEXT("Null DataStores marks NotifySystem invalid"), NotifySystem.IsAllDataValid);
	}

	DestroyPolyNATestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePolymorphicAbilityAndSystemsModuleTest,
	"FluxPrime.Core.PolymorphicAbility.GenericDispatchAndSystemsModuleIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimePolymorphicAbilityAndSystemsModuleTest::RunTest(const FString& Parameters)
{
	// 1. RegisterAbilityGeneric rejects invalid and non-FFluxPrimeBaseAbility structs.
	{
		FFluxPrimeTestAbilitySystemInspector Inspector;
		FInstancedStruct EmptyFragment;
		FInstancedStruct WrongFragment;
		WrongFragment.InitializeAs<FFluxPrimeWrapperInt32>();

		TestEqual(TEXT("RegisterAbilityGeneric rejects empty FInstancedStruct"),
			Inspector.AddGenericAbilityExecutor(EmptyFragment), INDEX_NONE);
		TestEqual(TEXT("RegisterAbilityGeneric rejects non-FFluxPrimeBaseAbility struct"),
			Inspector.AddGenericAbilityExecutor(WrongFragment), INDEX_NONE);
		TestEqual(TEXT("Rejected abilities leave executor list empty"), Inspector.GetRegisteredExecutorCount(), 0);
	}

	UWorld* TestWorld = CreatePolyNATestWorld();
	TestNotNull(TEXT("Test world created"), TestWorld);

	// 2. Build 3 archetypes:
	//    Archetype 0 -> Slash (Damage 25)
	//    Archetype 1 -> Slash (shared fragment! Damage 40 — must NOT double-init fragment)
	//    Archetype 2 -> Nova  (Damage 60)
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(3);

	FVector* Locs[3] = {};
	FRotator* Rots[3] = {};
	FFluxPrimeWrapperBool* Reqs[3] = {};
	FFluxPrimeWrapperBool* Alives[3] = {};
	FFluxPrimeWrapperInt32* NotifyReqs[3] = {};
	FFluxPrimeWrapperInt32* NotifyCounters[3] = {};

	for (int32 StoreIdx = 0; StoreIdx < 3; ++StoreIdx)
	{
		Stores[StoreIdx].SetTotalEntityCount(2);
		Stores[StoreIdx].SetActiveEntityCount(2);
		Locs[StoreIdx] = AddPolyNABuffer<FVector>(Stores[StoreIdx], TagPolyNALoc, TBaseStructure<FVector>::Get(), 2);
		Rots[StoreIdx] = AddPolyNABuffer<FRotator>(Stores[StoreIdx], TagPolyNARot, TBaseStructure<FRotator>::Get(), 2);
		Reqs[StoreIdx] = AddPolyNABuffer<FFluxPrimeWrapperBool>(Stores[StoreIdx], TagPolyNARequestAbility, FFluxPrimeWrapperBool::StaticStruct(), 2);
		Alives[StoreIdx] = AddPolyNABuffer<FFluxPrimeWrapperBool>(Stores[StoreIdx], TagPolyNAAlive, FFluxPrimeWrapperBool::StaticStruct(), 2);
		NotifyReqs[StoreIdx] = AddPolyNABuffer<FFluxPrimeWrapperInt32>(Stores[StoreIdx], TagPolyNARequestNotify, FFluxPrimeWrapperInt32::StaticStruct(), 2);
		NotifyCounters[StoreIdx] = AddPolyNABuffer<FFluxPrimeWrapperInt32>(Stores[StoreIdx], TagPolyNACounterA, FFluxPrimeWrapperInt32::StaticStruct(), 2);

		for (int32 Row = 0; Row < 2; ++Row)
		{
			Locs[StoreIdx][Row] = FVector((StoreIdx + 1) * 100.0, Row * 50.0, 0.0);
			Rots[StoreIdx][Row] = FRotator(0.0, 45.0, 0.0);
			Reqs[StoreIdx][Row].ValueBool = false;
			Alives[StoreIdx][Row].ValueBool = true;
			NotifyReqs[StoreIdx][Row].ValueInt32 = INDEX_NONE;
			NotifyCounters[StoreIdx][Row].ValueInt32 = 0;
		}
	}

	// 2a. Direct FFluxPrimeAbilitySystem initialization, shared fragment single-init, alive filtering, orientation, and empty/unmatched safety.
	{
		FFluxPrimeAbilitySystem AbilitySystem;
		AbilitySystem.DataTagConfig.EntityDataLocationConfig = MakePolyNADataConfig(TagPolyNALoc, TBaseStructure<FVector>::Get());
		AbilitySystem.DataTagConfig.EntityDataRotationConfig = MakePolyNADataConfig(TagPolyNARot, TBaseStructure<FRotator>::Get());
		AbilitySystem.DataTagConfig.EntityDataRequestAbilityConfig = MakePolyNADataConfig(TagPolyNARequestAbility, FFluxPrimeWrapperBool::StaticStruct());
		AbilitySystem.DataTagConfig.EntityDataConditionAliveConfig = MakePolyNADataConfig(TagPolyNAAlive, FFluxPrimeWrapperBool::StaticStruct());

		FInstancedStruct SlashFrag;
		SlashFrag.InitializeAs<FFluxPrimeTestCustomAbility>();
		auto& Slash = SlashFrag.GetMutable<FFluxPrimeTestCustomAbility>();
		Slash.Identity = TagPolyNAAbilitySlash;
		Slash.DeclaredConsumerTag = TagPolyNAConsumerExtra;
		Slash.bEmitTestDiagnostic = true;

		FInstancedStruct NovaFrag;
		NovaFrag.InitializeAs<FFluxPrimeTestCustomAbility>();
		NovaFrag.GetMutable<FFluxPrimeTestCustomAbility>().Identity = TagPolyNAAbilityNova;

		AbilitySystem.AddAbilityFragment(MoveTemp(SlashFrag));
		AbilitySystem.AddAbilityFragment(MoveTemp(NovaFrag));

		// Capability & validation forwarding.
		FFluxPrimeSystemFacts Facts;
		AbilitySystem.GetConfigurationFacts(Facts);
		TestEqual(TEXT("AbilitySystem provides AbilityExecutor capability"), Facts.ProvidedCapabilities.Num(), 1);
		TestEqual(TEXT("AbilitySystem publishes 2 AbilityTags"), Facts.AbilityTags.Num(), 2);

		TArray<FFluxPrimeDataConsumer> Consumers;
		AbilitySystem.GetDataConsumers(Consumers);
		TestEqual(TEXT("AbilitySystem forwards child ability GetDataConsumers"), Consumers.Num(), 1);

		FFluxPrimeConfigurationView View;
		TArray<FFluxPrimeConfigDiagnostic> Diagnostics;
		AbilitySystem.ValidateConfiguration(View, Diagnostics);
		TestEqual(TEXT("AbilitySystem forwards child ability ValidateConfiguration"), Diagnostics.Num(), 1);

		FFluxPrimeMeshOrientationConfig Orientation;
		Orientation.ForwardYawOffsetDegrees = -90.0f;

		const TArray<FGameplayTag> CatalogIdentities = { TagPolyNAAbilitySlash, TagPolyNAAbilitySlash, TagPolyNAAbilityNova };
		const TArray<float> DamageMap = { 25.0f, 40.0f, 60.0f };

		FFluxPrimeAbilitySystemsContext InitContext;
		InitContext.World = TestWorld;
		InitContext.DataStores = &Stores;
		InitContext.CatalogAbilityFragmentIdentity = CatalogIdentities;
		InitContext.DamageMapping = DamageMap;
		InitContext.MeshOrientation = &Orientation;

		AbilitySystem.Initialized(InitContext);
		TestTrue(TEXT("AbilitySystem initialized validly"), AbilitySystem.IsAllDataValid);
		TestEqual(TEXT("3 archetype executors registered"), AbilitySystem.GetRegisteredExecutorCount(), 3);

		const auto* SlashPtr = AbilitySystem.GetAbilityFragments()[0].GetPtr<FFluxPrimeTestCustomAbility>();
		const auto* NovaPtr = AbilitySystem.GetAbilityFragments()[1].GetPtr<FFluxPrimeTestCustomAbility>();
		TestEqual(TEXT("Shared Slash ability fragment initialized exactly once"), SlashPtr->InitCallCount, 1);
		TestEqual(TEXT("Nova ability fragment initialized once"), NovaPtr->InitCallCount, 1);
		TestTrue(TEXT("Custom ability observed World"), SlashPtr->bSawWorld);
		TestEqual(TEXT("Custom ability observed 3 stores"), SlashPtr->ObservedStoreCount, 3);

		// Idle tick: zero executions.
		AbilitySystem.ExecuteSystem(0.016f, Stores);
		TestEqual(TEXT("Idle tick triggers 0 Slash executions"), SlashPtr->ExecuteCallCount, 0);
		TestEqual(TEXT("Idle tick triggers 0 Nova executions"), NovaPtr->ExecuteCallCount, 0);

		// Trigger Row 0 on Archetype 0 (alive), Row 1 on Archetype 0 (dead -> skipped), Row 0 on Archetype 1 (alive), Row 1 on Archetype 2 (alive).
		Reqs[0][0].ValueBool = true;
		Alives[0][1].ValueBool = false;
		Reqs[0][1].ValueBool = true;
		Reqs[1][0].ValueBool = true;
		Reqs[2][1].ValueBool = true;

		AbilitySystem.ExecuteSystem(0.016f, Stores);

		TestEqual(TEXT("Slash fired twice (Archetype 0 + Archetype 1), skipping dead row"), SlashPtr->ExecuteCallCount, 2);
		TestTrue(TEXT("Slash accumulated damage 25 + 40 = 65"), FMath::IsNearlyEqual(SlashPtr->AccumulatedDamage, 65.0f));
		TestTrue(TEXT("Dead entity request remains untouched (skipped before consume)"), Reqs[0][1].ValueBool);
		TestFalse(TEXT("Alive fired request was cleared"), Reqs[0][0].ValueBool);
		TestFalse(TEXT("Archetype 1 fired request was cleared"), Reqs[1][0].ValueBool);

		TestEqual(TEXT("Nova fired once (Archetype 2)"), NovaPtr->ExecuteCallCount, 1);
		TestTrue(TEXT("Nova received damage 60"), FMath::IsNearlyEqual(NovaPtr->LastDamage, 60.0f));
		TestTrue(TEXT("Nova received travel yaw adjusted by MeshOrientation (+90)"),
			FMath::IsNearlyEqual(NovaPtr->LastRotation.Yaw, Orientation.ToTravelYaw(45.0f)));
		TestTrue(TEXT("Nova received entity location"), NovaPtr->LastLocation.Equals(Locs[2][1]));

		// Reset alive & requests for next test.
		Alives[0][1].ValueBool = true;
		Reqs[0][1].ValueBool = false;

		// Optional ConditionAlive omitted + unmatched/empty catalog identity degrades safely to empty executor.
		AbilitySystem.DataTagConfig.EntityDataConditionAliveConfig = FFluxPrimeDataConfig();
		const TArray<FGameplayTag> MixedIdentities = { TagPolyNAAbilitySlash, FGameplayTag(), TagPolyNAAbilityUnmatched };
		InitContext.CatalogAbilityFragmentIdentity = MixedIdentities;
		AbilitySystem.Initialized(InitContext);
		TestTrue(TEXT("AbilitySystem valid without optional ConditionAlive tag"), AbilitySystem.IsAllDataValid);

		Alives[0][0].ValueBool = false; // Ignored because ConditionAlive is omitted
		Reqs[0][0].ValueBool = true;
		Reqs[1][0].ValueBool = true; // Empty identity -> no-op
		Reqs[2][0].ValueBool = true; // Unmatched identity -> no-op
		const int32 PrevSlashCount = SlashPtr->ExecuteCallCount;
		AbilitySystem.ExecuteSystem(0.016f, Stores);
		TestEqual(TEXT("Without ConditionAlive, Slash fires even when alive buffer is false"), SlashPtr->ExecuteCallCount, PrevSlashCount + 1);
		TestFalse(TEXT("Unmatched archetype request consumed cleanly without crashing"), Reqs[2][0].ValueBool);
		Alives[0][0].ValueBool = true;

		// Null DataStores guard.
		AddExpectedError(TEXT("ABILITY SYSTEM :: cannot initialize without DataStores"),
			EAutomationExpectedErrorFlags::Contains, 1);
		FFluxPrimeAbilitySystemsContext NullAbilityContext;
		AbilitySystem.Initialized(NullAbilityContext);
		TestFalse(TEXT("Null DataStores marks AbilitySystem invalid"), AbilitySystem.IsAllDataValid);
	}

	// 2b. End-to-end polymorphic integration inside FFluxPrimeSystemsModule (CARD-10 + CARD-11).
	{
		UFluxPrimeSystemsConfiguration* SystemsConfig = NewObject<UFluxPrimeSystemsConfiguration>(GetTransientPackage());
		SystemsConfig->MeshOrientation.ForwardYawOffsetDegrees = -90.0f;

		// Add generic FFluxPrimeAnimationNotifySystem.
		FInstancedStruct NotifySysFrag;
		NotifySysFrag.InitializeAs<FFluxPrimeAnimationNotifySystem>();
		auto& NotifySys = NotifySysFrag.GetMutable<FFluxPrimeAnimationNotifySystem>();
		NotifySys.AvailableOnLocalServer = true;

		FInstancedStruct CustomNotifyFrag;
		CustomNotifyFrag.InitializeAs<FFluxPrimeTestCustomNotify>();
		auto& CustomNotify = CustomNotifyFrag.GetMutable<FFluxPrimeTestCustomNotify>();
		CustomNotify.SetNotifyTagForTest(TagPolyNANotifyAlpha);
		CustomNotify.RequestNotifyConfig = MakePolyNADataConfig(TagPolyNARequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
		CustomNotify.CounterConfig = MakePolyNADataConfig(TagPolyNACounterA, FFluxPrimeWrapperInt32::StaticStruct());
		CustomNotify.IncrementAmount = 7;
		NotifySys.AddNotifyFragment(MoveTemp(CustomNotifyFrag));
		SystemsConfig->SystemFragments.Add(MoveTemp(NotifySysFrag));

		// Add generic FFluxPrimeAbilitySystem.
		FInstancedStruct AbilitySysFrag;
		AbilitySysFrag.InitializeAs<FFluxPrimeAbilitySystem>();
		auto& AbilitySys = AbilitySysFrag.GetMutable<FFluxPrimeAbilitySystem>();
		AbilitySys.AvailableOnLocalServer = true;
		AbilitySys.DataTagConfig.EntityDataLocationConfig = MakePolyNADataConfig(TagPolyNALoc, TBaseStructure<FVector>::Get());
		AbilitySys.DataTagConfig.EntityDataRotationConfig = MakePolyNADataConfig(TagPolyNARot, TBaseStructure<FRotator>::Get());
		AbilitySys.DataTagConfig.EntityDataRequestAbilityConfig = MakePolyNADataConfig(TagPolyNARequestAbility, FFluxPrimeWrapperBool::StaticStruct());
		AbilitySys.DataTagConfig.EntityDataConditionAliveConfig = MakePolyNADataConfig(TagPolyNAAlive, FFluxPrimeWrapperBool::StaticStruct());
		AbilitySys.DefaultDamageMapping = { 15.0f, 30.0f, 45.0f };

		FInstancedStruct NovaFrag;
		NovaFrag.InitializeAs<FFluxPrimeTestCustomAbility>();
		NovaFrag.GetMutable<FFluxPrimeTestCustomAbility>().Identity = TagPolyNAAbilityNova;
		AbilitySys.AddAbilityFragment(MoveTemp(NovaFrag));
		SystemsConfig->SystemFragments.Add(MoveTemp(AbilitySysFrag));

		// Build EntityCatalog declaring RequestedAbilityTag via GetConfigurationFacts().
		UFluxPrimeTestAbilityEntityConfig* Entity0 = NewObject<UFluxPrimeTestAbilityEntityConfig>(GetTransientPackage());
		UFluxPrimeTestAbilityEntityConfig* Entity1 = NewObject<UFluxPrimeTestAbilityEntityConfig>(GetTransientPackage());
		UFluxPrimeTestAbilityEntityConfig* Entity2 = NewObject<UFluxPrimeTestAbilityEntityConfig>(GetTransientPackage());
		Entity2->RequestedAbilityTag = TagPolyNAAbilityNova;

		TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
		Catalog.SetNum(3);
		Catalog[0].EntityIdentity = Entity0;
		Catalog[1].EntityIdentity = Entity1;
		Catalog[2].EntityIdentity = Entity2;

		FFluxPrimeGlobalNotifyTable NotifyTable;
		const int32 AlphaID = NotifyTable.RegisterNotify(TagPolyNANotifyAlpha);

		FFluxPrimeSystemsModule Module;
		Module.SetSystemsConfiguration(SystemsConfig);

		FFluxPrimeSystemInitContext SysContext;
		SysContext.World = TestWorld;
		SysContext.DataStores = &Stores;
		SysContext.EntityCatalog = &Catalog;
		SysContext.GlobalNotifyTags = NotifyTable.View();
		SysContext.bHasAuthority = true;

		Module.InitializeSystems(SysContext);
		TestTrue(TEXT("FFluxPrimeSystemsModule initialized validly with Notify + Ability systems"), Module.IsAllDataValid);
		TestFalse(TEXT("Zero failed child system inits"), Module.HasFailedSystemInit());
		TestFalse(TEXT("Zero order violations (Notify -> Ability)"), Module.HasOrderViolations());

		NotifyReqs[0][0].ValueInt32 = AlphaID;
		NotifyCounters[0][0].ValueInt32 = 0;
		Reqs[2][0].ValueBool = true;

		Module.ExecuteModule(0.016f, Stores);

		TestEqual(TEXT("SystemsModule executed generic FFluxPrimeAnimationNotifySystem"), NotifyCounters[0][0].ValueInt32, 7);
		const FFluxPrimeAbilitySystem* RegisteredAbilitySys = Module.GetSystem<FFluxPrimeAbilitySystem>();
		TestNotNull(TEXT("SystemsModule registered FFluxPrimeAbilitySystem"), RegisteredAbilitySys);
		if (RegisteredAbilitySys)
		{
			const auto* NovaPtr = RegisteredAbilitySys->GetAbilityFragments()[0].GetPtr<FFluxPrimeTestCustomAbility>();
			TestEqual(TEXT("SystemsModule executed generic FFluxPrimeAbilitySystem for catalog archetype 2"),
				NovaPtr ? NovaPtr->ExecuteCallCount : 0, 1);
			TestTrue(TEXT("SystemsModule forwarded DefaultDamageMapping 45.0f"),
				NovaPtr && FMath::IsNearlyEqual(NovaPtr->LastDamage, 45.0f));
			TestTrue(TEXT("SystemsModule inherited SystemsConfiguration MeshOrientation"),
				NovaPtr && FMath::IsNearlyEqual(NovaPtr->LastRotation.Yaw, SystemsConfig->MeshOrientation.ToTravelYaw(45.0f)));
		}
	}

	DestroyPolyNATestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePolymorphicNotifyPolicyAndAuthorityTest,
	"FluxPrime.Core.PolymorphicNotify.AuthorityPolicyFactsAndSuppression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimePolymorphicNotifyPolicyAndAuthorityTest::RunTest(const FString& Parameters)
{
	// 1. Default FFluxPrimeNotifyBase fails closed with Unknown; SystemInitContext defaults are zero/false.
	{
		FFluxPrimeNotifyBase BaseNotify;
		TestTrue(TEXT("Base notify policy defaults to Unknown"),
			BaseNotify.GetAnimationAuthorityPolicy() == EFluxPrimeAnimationAuthorityPolicy::Unknown);

		FFluxPrimeSystemInitContext DefaultSysContext;
		TestFalse(TEXT("SystemInitContext.bHasAuthority defaults false"), DefaultSysContext.bHasAuthority);
		TestFalse(TEXT("SystemInitContext.bNetworked defaults false"), DefaultSysContext.bNetworked);
		TestFalse(TEXT("SystemInitContext.bReplicatedPlayback defaults false"), DefaultSysContext.bReplicatedPlayback);
		TestEqual(TEXT("SystemInitContext.SessionSeed defaults 0"), DefaultSysContext.SessionSeed, 0u);
		TestTrue(TEXT("SystemInitContext.NotifyFacts starts empty"),
			DefaultSysContext.NotifyFacts.GameplayNotifyTags.IsEmpty()
			&& DefaultSysContext.NotifyFacts.CosmeticNotifyTags.IsEmpty());
	}

	// 2. GetConfigurationFacts emits neutral GameplayNotifyTags / CosmeticNotifyTags by role; Unknown emits neither.
	{
		FFluxPrimeAnimationNotifySystem NotifySystem;
		NotifySystem.AvailableOnLocalServer = true;
		NotifySystem.AvailableOnLocalClient = true;

		auto MakeNotifyFrag = [](FGameplayTag Tag, EFluxPrimeAnimationAuthorityPolicy Policy)
		{
			FInstancedStruct Frag;
			Frag.InitializeAs<FFluxPrimeTestCustomNotify>();
			auto& Notify = Frag.GetMutable<FFluxPrimeTestCustomNotify>();
			Notify.SetNotifyTagForTest(Tag);
			Notify.PolicyOverride = Policy;
			Notify.RequestNotifyConfig = MakePolyNADataConfig(TagPolyNARequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
			Notify.CounterConfig = MakePolyNADataConfig(TagPolyNACounterA, FFluxPrimeWrapperInt32::StaticStruct());
			return Frag;
		};

		NotifySystem.AddNotifyFragment(MakeNotifyFrag(TagPolyNANotifyUnregistered, EFluxPrimeAnimationAuthorityPolicy::Unknown));
		NotifySystem.AddNotifyFragment(MakeNotifyFrag(TagPolyNANotifyAlpha, EFluxPrimeAnimationAuthorityPolicy::Cosmetic));
		NotifySystem.AddNotifyFragment(MakeNotifyFrag(TagPolyNANotifyBeta, EFluxPrimeAnimationAuthorityPolicy::Gameplay));

		FFluxPrimeSystemFacts Facts;
		NotifySystem.GetConfigurationFacts(Facts);

		TestEqual(TEXT("All 3 notifies reported as ConsumedNotifyTags"), Facts.ConsumedNotifyTags.Num(), 3);
		if (TestEqual(TEXT("Only Gameplay notify emits 1 server GameplayNotifyTag"), Facts.GameplayNotifyTags.Num(), 1))
		{
			TestEqual(TEXT("Gameplay tag matches Beta"), Facts.GameplayNotifyTags[0].Tag, TagPolyNANotifyBeta.GetTag());
			TestTrue(TEXT("Gameplay fact role is Server"), Facts.GameplayNotifyTags[0].Role == EFluxPrimeConfigRole::Server);
			TestEqual(TEXT("Gameplay fact field points to index 2"),
				Facts.GameplayNotifyTags[0].Field, FString(TEXT("NotifyFragments[2].NotifyTag")));
		}
		if (TestEqual(TEXT("Cosmetic notify emits Server + Client CosmeticNotifyTags"), Facts.CosmeticNotifyTags.Num(), 2))
		{
			TestEqual(TEXT("Server cosmetic tag matches Alpha"), Facts.CosmeticNotifyTags[0].Tag, TagPolyNANotifyAlpha.GetTag());
			TestTrue(TEXT("First cosmetic role is Server"), Facts.CosmeticNotifyTags[0].Role == EFluxPrimeConfigRole::Server);
			TestEqual(TEXT("Client cosmetic tag matches Alpha"), Facts.CosmeticNotifyTags[1].Tag, TagPolyNANotifyAlpha.GetTag());
			TestTrue(TEXT("Second cosmetic role is Client"), Facts.CosmeticNotifyTags[1].Role == EFluxPrimeConfigRole::Client);
			TestEqual(TEXT("Cosmetic fact field points to index 1"),
				Facts.CosmeticNotifyTags[0].Field, FString(TEXT("NotifyFragments[1].NotifyTag")));
		}

		// Client-only system omits server gameplay facts and emits only Client cosmetic facts.
		NotifySystem.AvailableOnLocalServer = false;
		NotifySystem.AvailableOnLocalClient = true;
		FFluxPrimeSystemFacts ClientFacts;
		NotifySystem.GetConfigurationFacts(ClientFacts);
		TestEqual(TEXT("Client-only system emits 0 GameplayNotifyTags"), ClientFacts.GameplayNotifyTags.Num(), 0);
		if (TestEqual(TEXT("Client-only system emits 1 Client CosmeticNotifyTag"), ClientFacts.CosmeticNotifyTags.Num(), 1))
		{
			TestTrue(TEXT("Client-only cosmetic fact role is Client"),
				ClientFacts.CosmeticNotifyTags[0].Role == EFluxPrimeConfigRole::Client);
		}
	}

	// 3. InitializeSystem forwards bHasAuthority and suppresses Gameplay Tier-2 notifies when !bHasAuthority.
	UWorld* TestWorld = CreatePolyNATestWorld();
	TestNotNull(TEXT("Test world created"), TestWorld);

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	Stores[0].SetTotalEntityCount(2);
	Stores[0].SetActiveEntityCount(2);
	auto* Req = AddPolyNABuffer<FFluxPrimeWrapperInt32>(Stores[0], TagPolyNARequestNotify, FFluxPrimeWrapperInt32::StaticStruct(), 2);
	auto* CounterA = AddPolyNABuffer<FFluxPrimeWrapperInt32>(Stores[0], TagPolyNACounterA, FFluxPrimeWrapperInt32::StaticStruct(), 2);
	auto* CounterB = AddPolyNABuffer<FFluxPrimeWrapperInt32>(Stores[0], TagPolyNACounterB, FFluxPrimeWrapperInt32::StaticStruct(), 2);

	FFluxPrimeGlobalNotifyTable NotifyTable;
	const int32 CosmeticID = NotifyTable.RegisterNotify(TagPolyNANotifyAlpha);
	const int32 GameplayID = NotifyTable.RegisterNotify(TagPolyNANotifyBeta);

	auto BuildNotifySystem = []()
	{
		FFluxPrimeAnimationNotifySystem Sys;
		FInstancedStruct CosmeticFrag;
		CosmeticFrag.InitializeAs<FFluxPrimeTestCustomNotify>();
		auto& Cosmetic = CosmeticFrag.GetMutable<FFluxPrimeTestCustomNotify>();
		Cosmetic.SetNotifyTagForTest(TagPolyNANotifyAlpha);
		Cosmetic.PolicyOverride = EFluxPrimeAnimationAuthorityPolicy::Cosmetic;
		Cosmetic.RequestNotifyConfig = MakePolyNADataConfig(TagPolyNARequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
		Cosmetic.CounterConfig = MakePolyNADataConfig(TagPolyNACounterA, FFluxPrimeWrapperInt32::StaticStruct());
		Cosmetic.IncrementAmount = 2;

		FInstancedStruct GameplayFrag;
		GameplayFrag.InitializeAs<FFluxPrimeTestCustomNotify>();
		auto& Gameplay = GameplayFrag.GetMutable<FFluxPrimeTestCustomNotify>();
		Gameplay.SetNotifyTagForTest(TagPolyNANotifyBeta);
		Gameplay.PolicyOverride = EFluxPrimeAnimationAuthorityPolicy::Gameplay;
		Gameplay.RequestNotifyConfig = MakePolyNADataConfig(TagPolyNARequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
		Gameplay.CounterConfig = MakePolyNADataConfig(TagPolyNACounterB, FFluxPrimeWrapperInt32::StaticStruct());
		Gameplay.IncrementAmount = 9;

		Sys.AddNotifyFragment(MoveTemp(CosmeticFrag));
		Sys.AddNotifyFragment(MoveTemp(GameplayFrag));
		return Sys;
	};

	// 3a. Authoritative init: both Cosmetic and Gameplay execute and observe bHasAuthority == true.
	{
		FFluxPrimeAnimationNotifySystem AuthSys = BuildNotifySystem();
		FFluxPrimeSystemInitContext SysContext;
		SysContext.World = TestWorld;
		SysContext.DataStores = &Stores;
		SysContext.GlobalNotifyTags = NotifyTable.View();
		SysContext.bHasAuthority = true;
		AuthSys.InitializeSystem(SysContext);

		TestEqual(TEXT("Authoritative system registers both notifies"), AuthSys.GetRegisteredNotifyCount(), 2);
		const auto* CosmeticPtr = AuthSys.GetNotifyFragments()[0].GetPtr<FFluxPrimeTestCustomNotify>();
		const auto* GameplayPtr = AuthSys.GetNotifyFragments()[1].GetPtr<FFluxPrimeTestCustomNotify>();
		TestTrue(TEXT("Cosmetic saw bHasAuthority == true"), CosmeticPtr && CosmeticPtr->bSawAuthority);
		TestTrue(TEXT("Gameplay saw bHasAuthority == true"), GameplayPtr && GameplayPtr->bSawAuthority);

		Req[0].ValueInt32 = CosmeticID;
		Req[1].ValueInt32 = GameplayID;
		CounterA[0].ValueInt32 = 0;
		CounterB[1].ValueInt32 = 0;
		AuthSys.ExecuteSystem(0.016f, Stores);
		TestEqual(TEXT("Authoritative cosmetic executed"), CounterA[0].ValueInt32, 2);
		TestEqual(TEXT("Authoritative gameplay executed"), CounterB[1].ValueInt32, 9);
	}

	// 3b. Non-authoritative init: Gameplay notify is skipped and blocked request is cleared; Cosmetic still executes.
	{
		FFluxPrimeAnimationNotifySystem ClientSys = BuildNotifySystem();
		FFluxPrimeSystemInitContext SysContext;
		SysContext.World = TestWorld;
		SysContext.DataStores = &Stores;
		SysContext.GlobalNotifyTags = NotifyTable.View();
		SysContext.bHasAuthority = false;
		ClientSys.InitializeSystem(SysContext);

		TestEqual(TEXT("Non-authoritative system registers only Cosmetic notify"), ClientSys.GetRegisteredNotifyCount(), 1);
		const auto* CosmeticPtr = ClientSys.GetNotifyFragments()[0].GetPtr<FFluxPrimeTestCustomNotify>();
		const auto* GameplayPtr = ClientSys.GetNotifyFragments()[1].GetPtr<FFluxPrimeTestCustomNotify>();
		TestFalse(TEXT("Cosmetic saw bHasAuthority == false"), CosmeticPtr && CosmeticPtr->bSawAuthority);
		TestEqual(TEXT("Suppressed Gameplay notify was never initialized"), GameplayPtr ? GameplayPtr->InitCallCount : -1, 0);

		Req[0].ValueInt32 = CosmeticID;
		Req[1].ValueInt32 = GameplayID;
		CounterA[0].ValueInt32 = 0;
		CounterB[1].ValueInt32 = 0;
		ClientSys.ExecuteSystem(0.016f, Stores);
		TestEqual(TEXT("Client cosmetic executed"), CounterA[0].ValueInt32, 2);
		TestEqual(TEXT("Client gameplay suppressed"), CounterB[1].ValueInt32, 0);
		TestEqual(TEXT("Blocked gameplay request cleared on client"), Req[1].ValueInt32, static_cast<int32>(INDEX_NONE));
	}

	DestroyPolyNATestWorld(TestWorld);
	return true;
}

#endif
