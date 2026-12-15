#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "FluxPrimeCrowdsCustomAbilityFallbackTestTypes.h"
#include "NativeGameplayTags.h"
#include "Systems/FluxPrimeCrowdsAbilitySystem.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCrowdsFallbackLoc, "FluxPrime.Test.CrowdsAbilityFallback.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCrowdsFallbackRot, "FluxPrime.Test.CrowdsAbilityFallback.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCrowdsFallbackReq, "FluxPrime.Test.CrowdsAbilityFallback.RequestAbility");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCrowdsFallbackAlive, "FluxPrime.Test.CrowdsAbilityFallback.Alive");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCrowdsFallbackCustom, "FluxPrime.Test.CrowdsAbilityFallback.Custom");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCrowdsFallbackProjectile, "FluxPrime.Test.CrowdsAbilityFallback.Projectile");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagCrowdsFallbackUnmatched, "FluxPrime.Test.CrowdsAbilityFallback.Unmatched");

namespace
{
struct FCrowdsTestAbilitySystemHarness : public FFluxPrimeCrowdsAbilitySystem
{
	void AppendAbilityFragment(FInstancedStruct&& Fragment)
	{
		AbilityFragments.Add(MoveTemp(Fragment));
	}
};

template<typename T>
T* AddCrowdsFallbackBuffer(FFluxPrimeArchetypeDataStore& Store, const FGameplayTag Tag, UScriptStruct* StructType, const int32 Capacity)
{
	if (!Store.AddBuffer(Tag, StructType, sizeof(T), Capacity))
	{
		return nullptr;
	}
	return reinterpret_cast<T*>(Store.GetRawBufferData(Store.GetDataID(Tag)));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsCustomAbilityFallbackTest,
	"FluxPrime.Crowds.AbilitySystem.GenericCustomAbilityFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsCustomAbilityFallbackTest::RunTest(const FString& Parameters)
{
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("Test world created"), TestWorld);
	if (!TestWorld)
	{
		return false;
	}

	// 4 archetypes:
	//   0 -> Custom Tier-2 ability (Damage 20)
	//   1 -> Same Custom Tier-2 ability (Damage 35; shared fragment must only initialize once)
	//   2 -> Built-in Crowds Projectile ability (verifies existing branch still registers cleanly)
	//   3 -> Unmatched tag (verifies safe empty-ability fallback)
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(4);

	FVector* Locs[4] = {};
	FRotator* Rots[4] = {};
	FFluxPrimeWrapperBool* Reqs[4] = {};
	FFluxPrimeWrapperBool* Alives[4] = {};

	for (int32 StoreIdx = 0; StoreIdx < 4; ++StoreIdx)
	{
		Stores[StoreIdx].SetTotalEntityCount(1);
		Stores[StoreIdx].SetActiveEntityCount(1);
		Locs[StoreIdx] = AddCrowdsFallbackBuffer<FVector>(Stores[StoreIdx], TagCrowdsFallbackLoc, TBaseStructure<FVector>::Get(), 1);
		Rots[StoreIdx] = AddCrowdsFallbackBuffer<FRotator>(Stores[StoreIdx], TagCrowdsFallbackRot, TBaseStructure<FRotator>::Get(), 1);
		Reqs[StoreIdx] = AddCrowdsFallbackBuffer<FFluxPrimeWrapperBool>(Stores[StoreIdx], TagCrowdsFallbackReq, FFluxPrimeWrapperBool::StaticStruct(), 1);
		Alives[StoreIdx] = AddCrowdsFallbackBuffer<FFluxPrimeWrapperBool>(Stores[StoreIdx], TagCrowdsFallbackAlive, FFluxPrimeWrapperBool::StaticStruct(), 1);

		Locs[StoreIdx][0] = FVector(StoreIdx * 100.0, 25.0, 0.0);
		Rots[StoreIdx][0] = FRotator(0.0, 30.0, 0.0);
		Reqs[StoreIdx][0].ValueBool = false;
		Alives[StoreIdx][0].ValueBool = true;
	}

	FCrowdsTestAbilitySystemHarness AbilitySystem;
	AbilitySystem.DataTagConfig.EntityDataLocationConfig.EntityDataTag = TagCrowdsFallbackLoc;
	AbilitySystem.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	AbilitySystem.DataTagConfig.EntityDataRotationConfig.EntityDataTag = TagCrowdsFallbackRot;
	AbilitySystem.DataTagConfig.EntityDataRotationConfig.ExpectedStructType = TBaseStructure<FRotator>::Get();
	AbilitySystem.DataTagConfig.EntityDataRequestAbilityConfig.EntityDataTag = TagCrowdsFallbackReq;
	AbilitySystem.DataTagConfig.EntityDataRequestAbilityConfig.ExpectedStructType = FFluxPrimeWrapperBool::StaticStruct();
	AbilitySystem.DataTagConfig.EntityDataConditionAliveConfig.EntityDataTag = TagCrowdsFallbackAlive;
	AbilitySystem.DataTagConfig.EntityDataConditionAliveConfig.ExpectedStructType = FFluxPrimeWrapperBool::StaticStruct();

	FFluxPrimeCrowdsProjectileAbility ProjectileAbility;
	ProjectileAbility.Identity = TagCrowdsFallbackProjectile;
	ProjectileAbility.bUseBatchedProjectiles = false;

	FFluxPrimeCrowdsTestCustomAbility CustomAbility;
	CustomAbility.Identity = TagCrowdsFallbackCustom;

	AbilitySystem.AppendAbilityFragment(FInstancedStruct::Make(ProjectileAbility));
	AbilitySystem.AppendAbilityFragment(FInstancedStruct::Make(CustomAbility));

	TArray<FGameplayTag> CatalogIdentities = {
		TagCrowdsFallbackCustom,
		TagCrowdsFallbackCustom,
		TagCrowdsFallbackProjectile,
		TagCrowdsFallbackUnmatched
	};

	FFluxPrimeCrowdsAbilitySystemsContext Context;
	Context.world = TestWorld;
	Context.catalogAbilityFragmentIdentity = &CatalogIdentities;
	Context.dataStores = &Stores;
	Context.damageMapping = { 20.0f, 35.0f, 50.0f, 10.0f };

	FFluxPrimeMeshOrientationConfig Orientation;
	Orientation.ForwardYawOffsetDegrees = -90.0f;
	AbilitySystem.MeshOrientation = &Orientation;

	AbilitySystem.Initialized(Context);
	TestTrue(TEXT("CrowdsAbilitySystem initialized validly with custom + projectile abilities"), AbilitySystem.IsAllDataValid);

	const auto* CustomPtr = AbilitySystem.GetAbilityFragments()[1].GetPtr<FFluxPrimeCrowdsTestCustomAbility>();
	TestNotNull(TEXT("Custom ability fragment stored"), CustomPtr);
	if (CustomPtr)
	{
		TestEqual(TEXT("Shared custom ability initialized exactly once across 2 archetypes"), CustomPtr->InitCallCount, 1);
		TestTrue(TEXT("Custom ability received World"), CustomPtr->bSawWorld);
		TestEqual(TEXT("Custom ability received DataStores count"), CustomPtr->ObservedStoreCount, 4);
	}

	Reqs[0][0].ValueBool = true;
	Reqs[1][0].ValueBool = true;
	Reqs[3][0].ValueBool = true; // Unmatched -> no-op

	AbilitySystem.ExecuteSystem(0.016f, Stores);

	if (CustomPtr)
	{
		TestEqual(TEXT("Custom ability executed twice via CrowdsAbilitySystem fallback"), CustomPtr->ExecuteCallCount, 2);
		TestTrue(TEXT("Custom ability accumulated damage 20 + 35 = 55"),
			FMath::IsNearlyEqual(CustomPtr->AccumulatedDamage, 55.0f));
		TestTrue(TEXT("Custom ability received last archetype location"), CustomPtr->LastLocation.Equals(Locs[1][0]));
		TestTrue(TEXT("Custom ability received MeshOrientation-adjusted travel yaw"),
			FMath::IsNearlyEqual(CustomPtr->LastRotation.Yaw, Orientation.ToTravelYaw(30.0f)));
	}
	TestFalse(TEXT("Archetype 0 request consumed"), Reqs[0][0].ValueBool);
	TestFalse(TEXT("Archetype 1 request consumed"), Reqs[1][0].ValueBool);
	TestFalse(TEXT("Unmatched archetype request consumed cleanly"), Reqs[3][0].ValueBool);

	TestWorld->DestroyWorld(false);
	return true;
}

#endif
