#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/InstancedStaticMeshComponent.h"
#include "Data/FluxPrimeCrowdsIdentity.h"
#include "Framework/Core/FluxPrimeBaseDataModule.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Generics/Systems/FluxPrimeRenderSystem.h"
#include "Modules/FluxPrimeCrowdsDataModule.h"
#include "NativeGameplayTags.h"
#include "UObject/UnrealType.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RenderTrimLocation, "FluxPrime.Tests.RenderTrim.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RenderTrimRotation, "FluxPrime.Tests.RenderTrim.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RenderTrimId, "FluxPrime.Tests.RenderTrim.Id");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RenderTrimSize, "FluxPrime.Tests.RenderTrim.Size");

namespace
{
struct FRenderUploadTrimFixture
{
public:
	explicit FRenderUploadTrimFixture(const TArray<int32>& PoolSizes, const FVector& InitialInstanceLocation)
	{
		const int32 NumArchetypes = PoolSizes.Num();
		Stores.SetNum(NumArchetypes);
		CatalogTotals.Reserve(NumArchetypes);
		Components.Reserve(NumArchetypes);

		FTransform InitialTransform;
		InitialTransform.SetLocation(InitialInstanceLocation);

		for (int32 Arch = 0; Arch < NumArchetypes; ++Arch)
		{
			const int32 PoolSize = PoolSizes[Arch];
			Stores[Arch].SetTotalEntityCount(PoolSize);
			Stores[Arch].SetActiveEntityCount(0);
			Stores[Arch].AddBuffer(TAG_RenderTrimLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), PoolSize);
			Stores[Arch].AddBuffer(TAG_RenderTrimRotation, TBaseStructure<FRotator>::Get(), sizeof(FRotator), PoolSize);
			Stores[Arch].AddBuffer(TAG_RenderTrimId, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), PoolSize);

			UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(GetTransientPackage());
			for (int32 Row = 0; Row < PoolSize; ++Row)
			{
				Component->AddInstance(InitialTransform, false);
			}

			Components.Add(Component);
			CatalogTotals.Add(static_cast<uint16>(PoolSize));
		}

		RenderSystem.DataTagConfig.EntityDataLocationConfig.EntityDataTag = TAG_RenderTrimLocation;
		RenderSystem.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		RenderSystem.DataTagConfig.EntityDataRotationConfig.EntityDataTag = TAG_RenderTrimRotation;
		RenderSystem.DataTagConfig.EntityDataRotationConfig.ExpectedStructType = TBaseStructure<FRotator>::Get();
		RenderSystem.DataTagConfig.EntityDataIdConfig.EntityDataTag = TAG_RenderTrimId;
		RenderSystem.DataTagConfig.EntityDataIdConfig.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();

		InitializeRenderSystem();
	}

	void InitializeRenderSystem()
	{
		FFluxPrimeRenderSystemsContext Context;
		Context.componentsISMC = &Components;
		Context.catalogTotal = &CatalogTotals;
		Context.dataStores = &Stores;
		RenderSystem.Initialized(Context);
	}

	void SetRowTransform(int32 Arch, int32 Row, const FVector& Location, const FRotator& Rotation)
	{
		FVector* Locations = reinterpret_cast<FVector*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_RenderTrimLocation)));
		FRotator* Rotations = reinterpret_cast<FRotator*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_RenderTrimRotation)));
		Locations[Row] = Location;
		Rotations[Row] = Rotation;
	}

	void TickRender()
	{
		RenderSystem.ExecuteSystem(0.016f, Stores);
	}

	FVector GetInstanceLocation(int32 Arch, int32 InstanceIndex) const
	{
		FTransform OutTransform = FTransform::Identity;
		Components[Arch]->GetInstanceTransform(InstanceIndex, OutTransform, false);
		return OutTransform.GetLocation();
	}

	FQuat GetInstanceRotation(int32 Arch, int32 InstanceIndex) const
	{
		FTransform OutTransform = FTransform::Identity;
		Components[Arch]->GetInstanceTransform(InstanceIndex, OutTransform, false);
		return OutTransform.GetRotation();
	}

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;
	TArray<uint16> CatalogTotals;
	FFluxPrimeRenderSystem RenderSystem;
};

void AddRenderTrimRegistryEntry(UFluxPrimeDataStoreConfiguration* Registry, FGameplayTag Tag, UScriptStruct* Type)
{
	FFluxPrimeDataConfigEditor Entry;
	Entry.DataTag = Tag;
	Entry.StructType = Type;
	Entry.AvailableOnLocalClient = true;
	Registry->DataConfigEditors.Add(Entry);
}

FFluxPrimeCrowdsDataModule MakeRenderTrimDataModule(UFluxPrimeDataStoreConfiguration* Registry)
{
	FFluxPrimeCrowdsDataModule Module;
	FObjectProperty* RegistryProperty = FindFProperty<FObjectProperty>(
		FFluxPrimeBaseDataModule::StaticStruct(), TEXT("DataStoreIdentity"));
	RegistryProperty->SetObjectPropertyValue_InContainer(&Module, Registry);

	Module.DataTagConfig.EntityDataLocationConfig.EntityDataTag = TAG_RenderTrimLocation;
	Module.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	Module.DataTagConfig.EntityDataRotationConfig.EntityDataTag = TAG_RenderTrimRotation;
	Module.DataTagConfig.EntityDataRotationConfig.ExpectedStructType = TBaseStructure<FRotator>::Get();
	Module.DataTagConfig.EntityDataIdConfig.EntityDataTag = TAG_RenderTrimId;
	Module.DataTagConfig.EntityDataIdConfig.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();
	Module.DataTagConfig.EntityDataSizeConfig.EntityDataTag = TAG_RenderTrimSize;
	Module.DataTagConfig.EntityDataSizeConfig.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();
	return Module;
}

void AddRenderTrimCatalogArchetype(
	TArray<FFluxPrimeArchetypeEntityCatalog>& Catalog,
	TArray<TObjectPtr<UInstancedStaticMeshComponent>>& Components,
	FName IdentityName,
	int32 PoolSize)
{
	UFluxPrimeCrowdsIdentity* Identity = NewObject<UFluxPrimeCrowdsIdentity>(GetTransientPackage());
	Identity->Identity = IdentityName;
	Identity->Size = 50;

	FFluxPrimeArchetypeEntityCatalog Entry;
	Entry.EntityIdentity = Identity;
	Entry.TotalEntityOnPool = PoolSize;
	Catalog.Add(Entry);
	Components.Add(NewObject<UInstancedStaticMeshComponent>(GetTransientPackage()));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeDataModuleInitialParkTest,
	"FluxPrime.High.RenderUploadTrim.DataModuleInitialPark",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeDataModuleInitialParkTest::RunTest(const FString& Parameters)
{
	UFluxPrimeDataStoreConfiguration* Registry = NewObject<UFluxPrimeDataStoreConfiguration>(GetTransientPackage());
	AddRenderTrimRegistryEntry(Registry, TAG_RenderTrimLocation, TBaseStructure<FVector>::Get());
	AddRenderTrimRegistryEntry(Registry, TAG_RenderTrimRotation, TBaseStructure<FRotator>::Get());
	AddRenderTrimRegistryEntry(Registry, TAG_RenderTrimId, FFluxPrimeWrapperInt16::StaticStruct());
	AddRenderTrimRegistryEntry(Registry, TAG_RenderTrimSize, FFluxPrimeWrapperInt16::StaticStruct());

	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;
	AddRenderTrimCatalogArchetype(Catalog, Components, TEXT("ArchA"), 8);
	AddRenderTrimCatalogArchetype(Catalog, Components, TEXT("ArchB"), 5);

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	FFluxPrimeCrowdsDataModule DataModule = MakeRenderTrimDataModule(Registry);
	FFluxPrimeCrowdsDataModuleContext Context;
	Context.crowdsComponents = &Components;
	Context.entityCatalog = &Catalog;
	Context.dataStores = &Stores;
	Context.hasAuthority = true;
	DataModule.Initialized(Context);

	TestTrue(TEXT("DataModule initialized cleanly"), DataModule.IsAllDataValid);
	TestEqual(TEXT("Two archetype stores created"), Stores.Num(), 2);

	const FVector ExpectedPark = FFluxPrimeRenderSystem::GetParkedLocation();
	for (int32 Arch = 0; Arch < Catalog.Num(); ++Arch)
	{
		const int32 PoolSize = Catalog[Arch].TotalEntityOnPool;
		TestEqual(TEXT("ISMC instance count matches pool size"), Components[Arch]->GetInstanceCount(), PoolSize);
		const auto* Ids = reinterpret_cast<const FFluxPrimeWrapperInt16*>(
			Stores[Arch].GetRawBufferData(DataModule.EntityDataIdID[Arch]));

		for (int32 Row = 0; Row < PoolSize; ++Row)
		{
			FTransform OutTransform = FTransform::Identity;
			TestTrue(TEXT("GetInstanceTransform succeeds"), Components[Arch]->GetInstanceTransform(Row, OutTransform, false));
			TestTrue(
				*FString::Printf(TEXT("Arch %d row %d initially parked at -100000"), Arch, Row),
				OutTransform.GetLocation().Equals(ExpectedPark, KINDA_SMALL_NUMBER));
			TestEqual(TEXT("Instance id matches row index"), static_cast<int32>(Ids[Row].ValueInt16), Row);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeRenderUploadTrimLifecycleTest,
	"FluxPrime.High.RenderUploadTrim.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeRenderUploadTrimLifecycleTest::RunTest(const FString& Parameters)
{
	const FVector UnparkedStart(123.0, 456.0, 789.0);
	const FVector Parked = FFluxPrimeRenderSystem::GetParkedLocation();
	FRenderUploadTrimFixture Fixture({ 10, 6 }, UnparkedStart);

	TestTrue(TEXT("Initial full upload flag starts true"), Fixture.RenderSystem.NeedsInitialFullUpload());

	// Tick 0: 0 active, unparked caller -> bNeedsInitialFullUpload forces one clean full park upload.
	Fixture.TickRender();
	TestFalse(TEXT("Initial full upload flag clears after first tick"), Fixture.RenderSystem.NeedsInitialFullUpload());
	TestEqual(TEXT("Tick 0 batch calls"), Fixture.RenderSystem.GetUploadStats().LastBatchUpdateCallCount, 2);
	TestEqual(TEXT("Tick 0 skipped count"), Fixture.RenderSystem.GetUploadStats().LastSkippedComponentCount, 0);
	TestEqual(TEXT("Tick 0 uploaded instances"), Fixture.RenderSystem.GetUploadStats().LastUploadedInstanceCount, 16);
	TestEqual(TEXT("Tick 0 arch 0 upload count"), Fixture.RenderSystem.GetLastUploadCounts()[0], 10);
	TestEqual(TEXT("Tick 0 arch 1 upload count"), Fixture.RenderSystem.GetLastUploadCounts()[1], 6);
	for (int32 i = 0; i < 10; ++i)
	{
		TestTrue(TEXT("Tick 0 parks arch 0 slot"), Fixture.GetInstanceLocation(0, i).Equals(Parked, KINDA_SMALL_NUMBER));
	}
	for (int32 i = 0; i < 6; ++i)
	{
		TestTrue(TEXT("Tick 0 parks arch 1 slot"), Fixture.GetInstanceLocation(1, i).Equals(Parked, KINDA_SMALL_NUMBER));
	}

	// Tick 1: 0 active steady-state -> completely skips BatchUpdateInstancesTransforms.
	Fixture.TickRender();
	TestEqual(TEXT("Tick 1 skips all batch updates"), Fixture.RenderSystem.GetUploadStats().LastBatchUpdateCallCount, 0);
	TestEqual(TEXT("Tick 1 records 2 skipped components"), Fixture.RenderSystem.GetUploadStats().LastSkippedComponentCount, 2);
	TestEqual(TEXT("Tick 1 uploaded instances is 0"), Fixture.RenderSystem.GetUploadStats().LastUploadedInstanceCount, 0);
	TestEqual(TEXT("Cumulative batch calls stays 2"), Fixture.RenderSystem.GetUploadStats().TotalBatchUpdateCallCount, 2);
	TestEqual(TEXT("Tick 1 arch 0 upload count"), Fixture.RenderSystem.GetLastUploadCounts()[0], 0);
	TestEqual(TEXT("Tick 1 arch 1 upload count"), Fixture.RenderSystem.GetLastUploadCounts()[1], 0);

	// Tick 2: spawn growth on arch 0 only (3 active), arch 1 stays 0 active.
	Fixture.Stores[0].SetActiveEntityCount(3);
	Fixture.SetRowTransform(0, 0, FVector(100.0, 200.0, 10.0), FRotator(15.0, 45.0, 25.0));
	Fixture.SetRowTransform(0, 1, FVector(300.0, 400.0, 20.0), FRotator(-10.0, 90.0, 5.0));
	Fixture.SetRowTransform(0, 2, FVector(500.0, 600.0, 30.0), FRotator(30.0, -120.0, -40.0));
	Fixture.TickRender();

	TestEqual(TEXT("Tick 2 batch calls = 1"), Fixture.RenderSystem.GetUploadStats().LastBatchUpdateCallCount, 1);
	TestEqual(TEXT("Tick 2 skipped = 1"), Fixture.RenderSystem.GetUploadStats().LastSkippedComponentCount, 1);
	TestEqual(TEXT("Tick 2 arch 0 uploads only 3"), Fixture.RenderSystem.GetLastUploadCounts()[0], 3);
	TestEqual(TEXT("Tick 2 arch 1 uploads 0"), Fixture.RenderSystem.GetLastUploadCounts()[1], 0);
	TestTrue(TEXT("Arch 0 row 0 live location"), Fixture.GetInstanceLocation(0, 0).Equals(FVector(100.0, 200.0, 10.0), KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Arch 0 row 0 yaw-only rotation"), Fixture.GetInstanceRotation(0, 0).Equals(FRotator(0.0, 45.0, 0.0).Quaternion(), KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Arch 0 row 2 live location"), Fixture.GetInstanceLocation(0, 2).Equals(FVector(500.0, 600.0, 30.0), KINDA_SMALL_NUMBER));
	for (int32 i = 3; i < 10; ++i)
	{
		TestTrue(TEXT("Arch 0 inactive tail stays parked"), Fixture.GetInstanceLocation(0, i).Equals(Parked, KINDA_SMALL_NUMBER));
	}
	for (int32 i = 0; i < 6; ++i)
	{
		TestTrue(TEXT("Arch 1 stays parked"), Fixture.GetInstanceLocation(1, i).Equals(Parked, KINDA_SMALL_NUMBER));
	}

	// Tick 3: growth on both archetypes (5 active on arch 0, 4 active on arch 1).
	Fixture.Stores[0].SetActiveEntityCount(5);
	Fixture.SetRowTransform(0, 3, FVector(700.0, 800.0, 40.0), FRotator(0.0, 10.0, 0.0));
	Fixture.SetRowTransform(0, 4, FVector(900.0, 1000.0, 50.0), FRotator(0.0, 20.0, 0.0));
	Fixture.Stores[1].SetActiveEntityCount(4);
	for (int32 i = 0; i < 4; ++i)
	{
		Fixture.SetRowTransform(1, i, FVector(1000.0 + i * 50.0, -200.0, 5.0), FRotator(0.0, i * 30.0, 0.0));
	}
	Fixture.TickRender();

	TestEqual(TEXT("Tick 3 batch calls = 2"), Fixture.RenderSystem.GetUploadStats().LastBatchUpdateCallCount, 2);
	TestEqual(TEXT("Tick 3 arch 0 uploads 5"), Fixture.RenderSystem.GetLastUploadCounts()[0], 5);
	TestEqual(TEXT("Tick 3 arch 1 uploads 4"), Fixture.RenderSystem.GetLastUploadCounts()[1], 4);
	TestTrue(TEXT("Arch 0 row 4 live"), Fixture.GetInstanceLocation(0, 4).Equals(FVector(900.0, 1000.0, 50.0), KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Arch 1 row 3 live"), Fixture.GetInstanceLocation(1, 3).Equals(FVector(1150.0, -200.0, 5.0), KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Arch 0 row 5 parked"), Fixture.GetInstanceLocation(0, 5).Equals(Parked, KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Arch 1 row 4 parked"), Fixture.GetInstanceLocation(1, 4).Equals(Parked, KINDA_SMALL_NUMBER));

	// Tick 4: compaction shrink (arch 0: 5 -> 2, arch 1: 4 -> 1). Must upload [0..PrevActive) to park vacated tail.
	Fixture.Stores[0].SwapManualBuffer(1, 4);
	Fixture.Stores[0].SetActiveEntityCount(2);
	Fixture.Stores[1].SwapManualBuffer(0, 3);
	Fixture.Stores[1].SetActiveEntityCount(1);
	Fixture.TickRender();

	TestEqual(TEXT("Tick 4 arch 0 uploads Max(2,5) = 5"), Fixture.RenderSystem.GetLastUploadCounts()[0], 5);
	TestEqual(TEXT("Tick 4 arch 1 uploads Max(1,4) = 4"), Fixture.RenderSystem.GetLastUploadCounts()[1], 4);
	TestTrue(TEXT("Arch 0 row 0 still live"), Fixture.GetInstanceLocation(0, 0).Equals(FVector(100.0, 200.0, 10.0), KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Arch 0 row 1 received swapped row 4"), Fixture.GetInstanceLocation(0, 1).Equals(FVector(900.0, 1000.0, 50.0), KINDA_SMALL_NUMBER));
	for (int32 i = 2; i < 10; ++i)
	{
		TestTrue(*FString::Printf(TEXT("Arch 0 vacated/tail row %d parked"), i), Fixture.GetInstanceLocation(0, i).Equals(Parked, KINDA_SMALL_NUMBER));
	}
	TestTrue(TEXT("Arch 1 row 0 received swapped row 3"), Fixture.GetInstanceLocation(1, 0).Equals(FVector(1150.0, -200.0, 5.0), KINDA_SMALL_NUMBER));
	for (int32 i = 1; i < 6; ++i)
	{
		TestTrue(*FString::Printf(TEXT("Arch 1 vacated/tail row %d parked"), i), Fixture.GetInstanceLocation(1, i).Equals(Parked, KINDA_SMALL_NUMBER));
	}

	// Tick 5: post-shrink steady state trims upload back down to {2, 1}.
	Fixture.TickRender();
	TestEqual(TEXT("Tick 5 arch 0 trims to 2"), Fixture.RenderSystem.GetLastUploadCounts()[0], 2);
	TestEqual(TEXT("Tick 5 arch 1 trims to 1"), Fixture.RenderSystem.GetLastUploadCounts()[1], 1);
	TestEqual(TEXT("Tick 5 total uploaded instances = 3"), Fixture.RenderSystem.GetUploadStats().LastUploadedInstanceCount, 3);

	// Tick 6: shrink all remaining active rows to 0 -> parks [0..2) and [0..1).
	Fixture.Stores[0].SetActiveEntityCount(0);
	Fixture.Stores[1].SetActiveEntityCount(0);
	Fixture.TickRender();
	TestEqual(TEXT("Tick 6 arch 0 uploads 2 to park"), Fixture.RenderSystem.GetLastUploadCounts()[0], 2);
	TestEqual(TEXT("Tick 6 arch 1 uploads 1 to park"), Fixture.RenderSystem.GetLastUploadCounts()[1], 1);
	TestTrue(TEXT("Arch 0 row 0 parked"), Fixture.GetInstanceLocation(0, 0).Equals(Parked, KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Arch 0 row 1 parked"), Fixture.GetInstanceLocation(0, 1).Equals(Parked, KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Arch 1 row 0 parked"), Fixture.GetInstanceLocation(1, 0).Equals(Parked, KINDA_SMALL_NUMBER));

	// Tick 7: steady zero again -> skips both components completely.
	Fixture.TickRender();
	TestEqual(TEXT("Tick 7 skips both components"), Fixture.RenderSystem.GetUploadStats().LastBatchUpdateCallCount, 0);
	TestEqual(TEXT("Tick 7 skipped count = 2"), Fixture.RenderSystem.GetUploadStats().LastSkippedComponentCount, 2);

	// Tick 8: full pool saturation uploads exact pool sizes {10, 6}.
	Fixture.Stores[0].SetActiveEntityCount(10);
	Fixture.Stores[1].SetActiveEntityCount(6);
	for (int32 i = 0; i < 10; ++i)
	{
		Fixture.SetRowTransform(0, i, FVector(i * 10.0, 1.0, 2.0), FRotator::ZeroRotator);
	}
	for (int32 i = 0; i < 6; ++i)
	{
		Fixture.SetRowTransform(1, i, FVector(i * 20.0, 3.0, 4.0), FRotator::ZeroRotator);
	}
	Fixture.TickRender();
	TestEqual(TEXT("Tick 8 arch 0 full pool"), Fixture.RenderSystem.GetLastUploadCounts()[0], 10);
	TestEqual(TEXT("Tick 8 arch 1 full pool"), Fixture.RenderSystem.GetLastUploadCounts()[1], 6);
	TestTrue(TEXT("Arch 0 last slot live"), Fixture.GetInstanceLocation(0, 9).Equals(FVector(90.0, 1.0, 2.0), KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Arch 1 last slot live"), Fixture.GetInstanceLocation(1, 5).Equals(FVector(100.0, 3.0, 4.0), KINDA_SMALL_NUMBER));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeRenderUploadTrimReInitTest,
	"FluxPrime.High.RenderUploadTrim.ReInitAndIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeRenderUploadTrimReInitTest::RunTest(const FString& Parameters)
{
	UFluxPrimeDataStoreConfiguration* Registry = NewObject<UFluxPrimeDataStoreConfiguration>(GetTransientPackage());
	AddRenderTrimRegistryEntry(Registry, TAG_RenderTrimLocation, TBaseStructure<FVector>::Get());
	AddRenderTrimRegistryEntry(Registry, TAG_RenderTrimRotation, TBaseStructure<FRotator>::Get());
	AddRenderTrimRegistryEntry(Registry, TAG_RenderTrimId, FFluxPrimeWrapperInt16::StaticStruct());
	AddRenderTrimRegistryEntry(Registry, TAG_RenderTrimSize, FFluxPrimeWrapperInt16::StaticStruct());

	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;
	AddRenderTrimCatalogArchetype(Catalog, Components, TEXT("ArchReInit"), 8);

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	FFluxPrimeCrowdsDataModule DataModule = MakeRenderTrimDataModule(Registry);
	FFluxPrimeCrowdsDataModuleContext DataContext;
	DataContext.crowdsComponents = &Components;
	DataContext.entityCatalog = &Catalog;
	DataContext.dataStores = &Stores;
	DataContext.hasAuthority = true;
	DataModule.Initialized(DataContext);
	TestTrue(TEXT("DataModule valid"), DataModule.IsAllDataValid);

	TArray<uint16> CatalogTotals = { 8 };
	FFluxPrimeRenderSystem RenderSystem;
	RenderSystem.DataTagConfig.EntityDataLocationConfig.EntityDataTag = TAG_RenderTrimLocation;
	RenderSystem.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	RenderSystem.DataTagConfig.EntityDataRotationConfig.EntityDataTag = TAG_RenderTrimRotation;
	RenderSystem.DataTagConfig.EntityDataRotationConfig.ExpectedStructType = TBaseStructure<FRotator>::Get();
	RenderSystem.DataTagConfig.EntityDataIdConfig.EntityDataTag = TAG_RenderTrimId;
	RenderSystem.DataTagConfig.EntityDataIdConfig.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();

	FFluxPrimeRenderSystemsContext RenderContext;
	RenderContext.componentsISMC = &Components;
	RenderContext.catalogTotal = &CatalogTotals;
	RenderContext.dataStores = &Stores;
	RenderSystem.Initialized(RenderContext);

	// Advance into steady trimmed state with 3 active rows.
	Stores[0].SetActiveEntityCount(3);
	FVector* Locations = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_RenderTrimLocation)));
	Locations[0] = FVector(10.0, 20.0, 30.0);
	Locations[1] = FVector(40.0, 50.0, 60.0);
	Locations[2] = FVector(70.0, 80.0, 90.0);
	RenderSystem.ExecuteSystem(0.016f, Stores);
	RenderSystem.ExecuteSystem(0.016f, Stores);

	TestFalse(TEXT("Steady state cleared initial upload flag"), RenderSystem.NeedsInitialFullUpload());
	TestEqual(TEXT("Steady state PrevActiveCounts == 3"), RenderSystem.GetPrevActiveCounts()[0], 3);
	TestEqual(TEXT("Steady state upload trimmed to 3"), RenderSystem.GetLastUploadCounts()[0], 3);

	// Perturb an inactive tail slot directly on ISMC, reset active count to 0, then re-initialize RenderSystem.
	FTransform Perturbed;
	Perturbed.SetLocation(FVector(555.0, 666.0, 777.0));
	Components[0]->UpdateInstanceTransform(6, Perturbed, false, false, false);
	Stores[0].SetActiveEntityCount(0);

	RenderSystem.Initialized(RenderContext);
	TestTrue(TEXT("Re-init restores bNeedsInitialFullUpload"), RenderSystem.NeedsInitialFullUpload());
	TestEqual(TEXT("Re-init resets PrevActiveCounts to 0"), RenderSystem.GetPrevActiveCounts()[0], 0);
	TestEqual(TEXT("Re-init resets TotalBatchUpdateCallCount"), RenderSystem.GetUploadStats().TotalBatchUpdateCallCount, 0);
	TestEqual(TEXT("Re-init resets TotalSkippedComponentCount"), RenderSystem.GetUploadStats().TotalSkippedComponentCount, 0);
	TestEqual(TEXT("Re-init resets TotalUploadedInstanceCount"), RenderSystem.GetUploadStats().TotalUploadedInstanceCount, 0);

	// First tick after re-init must do full park upload and fix the perturbed tail slot.
	RenderSystem.ExecuteSystem(0.016f, Stores);
	TestFalse(TEXT("Post-re-init tick clears initial full upload flag"), RenderSystem.NeedsInitialFullUpload());
	TestEqual(TEXT("Post-re-init tick uploads full pool size 8"), RenderSystem.GetLastUploadCounts()[0], 8);
	FTransform OutTransform = FTransform::Identity;
	Components[0]->GetInstanceTransform(6, OutTransform, false);
	TestTrue(
		TEXT("Post-re-init full upload re-parks perturbed tail slot"),
		OutTransform.GetLocation().Equals(FFluxPrimeRenderSystem::GetParkedLocation(), KINDA_SMALL_NUMBER));

	// Second tick at 0 active skips completely.
	RenderSystem.ExecuteSystem(0.016f, Stores);
	TestEqual(TEXT("Second tick after re-init skips batch update"), RenderSystem.GetUploadStats().LastBatchUpdateCallCount, 0);
	TestEqual(TEXT("Second tick after re-init increments skip count"), RenderSystem.GetUploadStats().LastSkippedComponentCount, 1);

	return true;
}

#endif
