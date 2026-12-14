#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Generics/Systems/FluxPrimeBoidsSystem.h"
#include "Generics/Systems/FluxPrimeSpatialGridSystem.h"
#include "Generics/Systems/Navigation/FluxPrimeNavigationSystem.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "UObject/UnrealType.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpatialGridTestLocation, "FluxPrime.Tests.SpatialGrid.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpatialGridTestCellId, "FluxPrime.Tests.SpatialGrid.CellId");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpatialGridTestAltLocation, "FluxPrime.Tests.SpatialGrid.AltLocation");

namespace
{
/** Grid geometry the system initializes with: 200 x 200 cells of 100 units from -10000. */
constexpr int32 TestCellWidth = 200;
constexpr int32 TestCellSize = 100;

int32 ExpectedCellId(const FVector& Location)
{
	const int32 CellX = FMath::Clamp(FMath::FloorToInt((Location.X + 10000.0) / TestCellSize), 0, TestCellWidth - 1);
	const int32 CellY = FMath::Clamp(FMath::FloorToInt((Location.Y + 10000.0) / TestCellSize), 0, TestCellWidth - 1);
	return (CellY * TestCellWidth) + CellX;
}

FSpatialGridSystemDataTagConfig* GetTagConfig(FFluxPrimeSpatialGridSystem& Grid)
{
	auto* ConfigProperty = FindFProperty<FStructProperty>(
		FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("DataTagConfig"));
	return ConfigProperty
		? ConfigProperty->ContainerPtrToValuePtr<FSpatialGridSystemDataTagConfig>(&Grid)
		: nullptr;
}

bool AddGridStore(TArray<FFluxPrimeArchetypeDataStore>& Stores, int32 RowCount)
{
	Stores.AddDefaulted();
	FFluxPrimeArchetypeDataStore& Store = Stores.Last();

	const bool bLocation = Store.AddBuffer(TAG_SpatialGridTestLocation,
		TBaseStructure<FVector>::Get(), sizeof(FVector), RowCount);
	const bool bCellId = Store.AddBuffer(TAG_SpatialGridTestCellId,
		FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), RowCount);

	Store.SetActiveEntityCount(RowCount);
	Store.SetTotalEntityCount(RowCount);
	return bLocation && bCellId;
}

FVector* LocationsOf(FFluxPrimeArchetypeDataStore& Store)
{
	return reinterpret_cast<FVector*>(Store.GetRawBufferData(Store.GetDataID(TAG_SpatialGridTestLocation)));
}

FFluxPrimeWrapperInt32* CellIdsOf(FFluxPrimeArchetypeDataStore& Store)
{
	return reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(Store.GetDataID(TAG_SpatialGridTestCellId)));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSpatialGridLayoutTest, "FluxPrime.Critical.SpatialGridLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * The boids separation pass and the raycast system read GridCounts and GridOffsets after
 * UpdateSpatialGridSystem returns: they fetch the count of a cell and only then the offset.
 * A grid that zeroes its counts when the rebuild ends makes every one of those consumers see
 * an empty world, which is exactly what silently disabled boids separation once.
 */
bool FFluxPrimeSpatialGridLayoutTest::RunTest(const FString& Parameters)
{
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	TestTrue(TEXT("First store registers grid buffers"), AddGridStore(Stores, 4));
	TestTrue(TEXT("Second store registers grid buffers"), AddGridStore(Stores, 1));

	FFluxPrimeSpatialGridSystem Grid;
	FSpatialGridSystemDataTagConfig* Config = GetTagConfig(Grid);
	if (!TestNotNull(TEXT("Grid exposes its tag config"), Config)) return false;

	Config->EntityDataLocationConfig.EntityDataTag = TAG_SpatialGridTestLocation;
	Config->EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	Config->EntityDataCellIdConfig.EntityDataTag = TAG_SpatialGridTestCellId;
	Config->EntityDataCellIdConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();

	Grid.Initialized(Stores);
	TestEqual(TEXT("Grid records TotalCells on Initialized"),
		Grid.GetTotalCells(), TestCellWidth * TestCellWidth);
	TestEqual(TEXT("Grid defers GridCounts allocation until first full build"),
		Grid.GetGridCounts().Num(), 0);
	TestEqual(TEXT("Grid defers GridOffsets allocation until first full build"),
		Grid.GetGridOffsets().Num(), 0);
	TestEqual(TEXT("Grid allocates zero local buffer elements on Initialized"),
		Grid.GetLocalGridBufferElementCount(), 0);

	// Three rows of the first archetype plus all of the second share one cell; the fourth
	// row of the first archetype sits in the next cell along.
	FVector* FirstLocations = LocationsOf(Stores[0]);
	FirstLocations[0] = FVector(0.0, 0.0, 0.0);
	FirstLocations[1] = FVector(10.0, 0.0, 0.0);
	FirstLocations[2] = FVector(20.0, 0.0, 0.0);
	FirstLocations[3] = FVector(150.0, 0.0, 0.0);
	LocationsOf(Stores[1])[0] = FVector(0.0, 0.0, 0.0);

	const int32 SharedCell = ExpectedCellId(FVector(0.0, 0.0, 0.0));
	const int32 SecondCell = ExpectedCellId(FVector(150.0, 0.0, 0.0));

	Grid.UpdateSpatialGridSystem(Stores);

	TestEqual(TEXT("Grid allocates one count per cell on first full build"),
		Grid.GetGridCounts().Num(), TestCellWidth * TestCellWidth);
	TestEqual(TEXT("Grid allocates one offset per cell on first full build"),
		Grid.GetGridOffsets().Num(), TestCellWidth * TestCellWidth);

	TestEqual(TEXT("Shared cell id is the expected one"), SharedCell, 20100);
	TestEqual(TEXT("Second cell id is the expected one"), SecondCell, 20101);
	TestEqual(TEXT("Cell id buffer is written for the first archetype"),
		CellIdsOf(Stores[0])[0].ValueInt32, SharedCell);
	TestEqual(TEXT("Cell id buffer is written for the last row"),
		CellIdsOf(Stores[0])[3].ValueInt32, SecondCell);

	// The regression this test exists for: counts must survive the rebuild.
	TestEqual(TEXT("Shared cell keeps its member count"),
		Grid.GetGridCounts()[SharedCell], 4);
	TestEqual(TEXT("Second cell keeps its member count"),
		Grid.GetGridCounts()[SecondCell], 1);
	TestEqual(TEXT("An unused cell stays empty"), Grid.GetGridCounts()[0], 0);

	TestEqual(TEXT("First occupied cell starts at offset zero"),
		Grid.GetGridOffsets()[SharedCell], 0);
	TestEqual(TEXT("Second occupied cell follows the first"),
		Grid.GetGridOffsets()[SecondCell], 4);

	const TArray<FFluxPrimeGridMemberData>& Members = Grid.GetGridMembers();
	TestEqual(TEXT("Member array covers every active row"), Members.Num(), 5);

	// Members of a cell keep (archetype, row) order so the boids own-cell half scan is exhaustive.
	const int32 ExpectedTypes[4] = { 0, 0, 0, 1 };
	const int32 ExpectedRows[4] = { 0, 1, 2, 0 };
	for (int32 Index = 0; Index < 4; ++Index)
	{
		TestEqual(TEXT("Shared cell member type"), Members[Index].EntityType, ExpectedTypes[Index]);
		TestEqual(TEXT("Shared cell member row"), Members[Index].EntityIndex, ExpectedRows[Index]);
	}
	TestEqual(TEXT("Second cell member type"), Members[4].EntityType, 0);
	TestEqual(TEXT("Second cell member row"), Members[4].EntityIndex, 3);

	TestTrue(TEXT("Member caches its location X"),
		FMath::IsNearlyEqual(Members[1].LocationX, 10.0f, 0.001f));
	TestTrue(TEXT("Member caches its location Y"),
		FMath::IsNearlyEqual(Members[1].LocationY, 0.0f, 0.001f));

	// Second rebuild: the previous counts must not leak into the new layout.
	const int32 MovedCell = ExpectedCellId(FVector(5000.0, 0.0, 0.0));
	FirstLocations[0] = FVector(5000.0, 0.0, 0.0);

	Grid.UpdateSpatialGridSystem(Stores);

	TestEqual(TEXT("Source cell drops one member"), Grid.GetGridCounts()[SharedCell], 3);
	TestEqual(TEXT("Second cell keeps its member"), Grid.GetGridCounts()[SecondCell], 1);
	TestEqual(TEXT("Destination cell gains one member"), Grid.GetGridCounts()[MovedCell], 1);
	TestEqual(TEXT("An unused cell stays empty after a rebuild"), Grid.GetGridCounts()[0], 0);

	TestEqual(TEXT("Layout is unchanged for the source cell"),
		Grid.GetGridOffsets()[SharedCell], 0);
	TestEqual(TEXT("Second cell moves up by the dropped member"),
		Grid.GetGridOffsets()[SecondCell], 3);
	TestEqual(TEXT("Destination cell follows the second cell"),
		Grid.GetGridOffsets()[MovedCell], 4);

	TestEqual(TEXT("Moved row is now the only member of its cell"),
		Grid.GetGridMembers()[4].EntityIndex, 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSpatialGridOccupiedCellsTest, "FluxPrime.Critical.SpatialGridOccupiedCells",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * The boids scan iterates the cells that actually hold members instead of every entity.
 * It needs the occupied list to be exactly the cells with a count after the rebuild, in
 * ascending order, and to shrink again when a cell empties out.
 */
bool FFluxPrimeSpatialGridOccupiedCellsTest::RunTest(const FString& Parameters)
{
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	TestTrue(TEXT("First store registers grid buffers"), AddGridStore(Stores, 2));
	TestTrue(TEXT("Second store registers grid buffers"), AddGridStore(Stores, 1));

	FFluxPrimeSpatialGridSystem Grid;
	FSpatialGridSystemDataTagConfig* Config = GetTagConfig(Grid);
	if (!TestNotNull(TEXT("Grid exposes its tag config"), Config)) return false;

	Config->EntityDataLocationConfig.EntityDataTag = TAG_SpatialGridTestLocation;
	Config->EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	Config->EntityDataCellIdConfig.EntityDataTag = TAG_SpatialGridTestCellId;
	Config->EntityDataCellIdConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();

	Grid.Initialized(Stores);

	FVector* FirstLocations = LocationsOf(Stores[0]);
	FirstLocations[0] = FVector(0.0, 0.0, 0.0);
	FirstLocations[1] = FVector(0.0, 0.0, 0.0);
	LocationsOf(Stores[1])[0] = FVector(150.0, 0.0, 0.0);

	Grid.UpdateSpatialGridSystem(Stores);

	const TArray<int32>& Occupied = Grid.GetOccupiedCells();
	TestEqual(TEXT("Two cells are occupied"), Occupied.Num(), 2);
	TestEqual(TEXT("First occupied cell is the ascending lower cell"), Occupied[0], 20100);
	TestEqual(TEXT("Second occupied cell follows it"), Occupied[1], 20101);
	for (const int32 CellId : Occupied)
	{
		TestTrue(TEXT("Every listed cell holds at least one member"), Grid.GetGridCounts()[CellId] > 0);
	}

	const int32 MovedCell = ExpectedCellId(FVector(5000.0, 0.0, 0.0));
	FirstLocations[0] = FVector(5000.0, 0.0, 0.0);
	Grid.UpdateSpatialGridSystem(Stores);

	TestEqual(TEXT("The moved row adds a third occupied cell"), Occupied.Num(), 3);
	TestEqual(TEXT("Ascending order puts the source cell first"), Occupied[0], 20100);
	TestEqual(TEXT("The second cell keeps its place"), Occupied[1], 20101);
	TestEqual(TEXT("The destination cell sorts last"), Occupied[2], MovedCell);

	FirstLocations[0] = FVector(0.0, 0.0, 0.0);
	FirstLocations[1] = FVector(0.0, 0.0, 0.0);
	LocationsOf(Stores[1])[0] = FVector(0.0, 0.0, 0.0);
	Grid.UpdateSpatialGridSystem(Stores);

	TestEqual(TEXT("Everything in one cell leaves a single occupied cell"), Occupied.Num(), 1);
	TestEqual(TEXT("That cell is the shared one"), Occupied[0], 20100);

	Stores[0].SetActiveEntityCount(0);
	Stores[1].SetActiveEntityCount(0);
	Grid.UpdateSpatialGridSystem(Stores);

	TestEqual(TEXT("An empty world reports no occupied cell"), Occupied.Num(), 0);
	return true;
}

namespace
{
bool ConfigureDefaultTestGrid(FFluxPrimeSpatialGridSystem& Grid)
{
	FSpatialGridSystemDataTagConfig* Config = GetTagConfig(Grid);
	if (!Config) return false;

	Config->EntityDataLocationConfig.EntityDataTag = TAG_SpatialGridTestLocation;
	Config->EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	Config->EntityDataCellIdConfig.EntityDataTag = TAG_SpatialGridTestCellId;
	Config->EntityDataCellIdConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();
	return true;
}

bool VerifyGridParity(FAutomationTestBase& Test, const TCHAR* Context,
	FFluxPrimeSpatialGridSystem& Actual, FFluxPrimeSpatialGridSystem& Reference,
	const int32 ActiveTotal)
{
	const TArray<int32>& ActualOccupied = Actual.GetOccupiedCells();
	const TArray<int32>& ReferenceOccupied = Reference.GetOccupiedCells();
	if (!Test.TestEqual(FString::Printf(TEXT("%s: occupied cell count matches reference"), Context),
		ActualOccupied.Num(), ReferenceOccupied.Num()))
	{
		return false;
	}

	const TArray<int32>& ActualCounts = Actual.GetGridCounts();
	const TArray<int32>& ReferenceCounts = Reference.GetGridCounts();
	const TArray<int32>& ActualOffsets = Actual.GetGridOffsets();
	const TArray<int32>& ReferenceOffsets = Reference.GetGridOffsets();
	for (int32 Index = 0; Index < ReferenceOccupied.Num(); ++Index)
	{
		const int32 CellId = ReferenceOccupied[Index];
		Test.TestEqual(FString::Printf(TEXT("%s: occupied cell[%d] matches"), Context, Index),
			ActualOccupied[Index], CellId);
		Test.TestEqual(FString::Printf(TEXT("%s: cell %d count matches"), Context, CellId),
			ActualCounts[CellId], ReferenceCounts[CellId]);
		Test.TestEqual(FString::Printf(TEXT("%s: cell %d offset matches"), Context, CellId),
			ActualOffsets[CellId], ReferenceOffsets[CellId]);
	}

	const TArray<FFluxPrimeGridMemberData>& ActualMembers = Actual.GetGridMembers();
	const TArray<FFluxPrimeGridMemberData>& ReferenceMembers = Reference.GetGridMembers();
	if (!Test.TestTrue(FString::Printf(TEXT("%s: member buffer covers active rows"), Context),
		ActualMembers.Num() >= ActiveTotal && ReferenceMembers.Num() >= ActiveTotal))
	{
		return false;
	}

	for (int32 Index = 0; Index < ActiveTotal; ++Index)
	{
		Test.TestEqual(FString::Printf(TEXT("%s: member[%d] type matches"), Context, Index),
			ActualMembers[Index].EntityType, ReferenceMembers[Index].EntityType);
		Test.TestEqual(FString::Printf(TEXT("%s: member[%d] index matches"), Context, Index),
			ActualMembers[Index].EntityIndex, ReferenceMembers[Index].EntityIndex);
		Test.TestTrue(FString::Printf(TEXT("%s: member[%d] X matches"), Context, Index),
			FMath::IsNearlyEqual(ActualMembers[Index].LocationX, ReferenceMembers[Index].LocationX, 0.001f));
		Test.TestTrue(FString::Printf(TEXT("%s: member[%d] Y matches"), Context, Index),
			FMath::IsNearlyEqual(ActualMembers[Index].LocationY, ReferenceMembers[Index].LocationY, 0.001f));
	}

	return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSpatialGridLazyAndSharedTest, "FluxPrime.High.SpatialGridLazyAndShared",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * Verifies CARD-19 (C7):
 * 1. Lazy allocation keeps cell-id-only consumers (Navigation/Animation) at 0 grid-buffer elements.
 * 2. Reflection locates SpatialGridSystem on Navigation/Boids and HasMatchingConfig rejects mismatches.
 * 3. Shared pre-Movement grid lets producer UpdateCellIds build once and consumer UpdateSpatialGridSystem
 *    skip rebuilding in O(archetypes) while serving exact parity with an unbound standalone grid.
 * 4. CompactionGeneration changes, ActiveEntityCount changes, and frame advances automatically rebuild.
 * 5. Unbinding falls back cleanly to local buffers with standalone parity.
 */
bool FFluxPrimeSpatialGridLazyAndSharedTest::RunTest(const FString& Parameters)
{
	const uint64 SavedFrameCounter = GFrameCounter;
	ON_SCOPE_EXIT
	{
		GFrameCounter = SavedFrameCounter;
	};

	// 1. Lazy allocation on a cell-id-only consumer (e.g., Animation or unbound Navigation).
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		TestTrue(TEXT("Lazy store 0 created"), AddGridStore(Stores, 3));
		TestTrue(TEXT("Lazy store 1 created"), AddGridStore(Stores, 2));

		LocationsOf(Stores[0])[0] = FVector(0.0, 0.0, 0.0);
		LocationsOf(Stores[0])[1] = FVector(150.0, 0.0, 0.0);
		LocationsOf(Stores[0])[2] = FVector(-500.0, 250.0, 0.0);
		LocationsOf(Stores[1])[0] = FVector(150.0, 0.0, 0.0);
		LocationsOf(Stores[1])[1] = FVector(2000.0, -1000.0, 0.0);

		FFluxPrimeSpatialGridSystem CellIdOnlyGrid;
		if (!TestTrue(TEXT("CellIdOnlyGrid configured"), ConfigureDefaultTestGrid(CellIdOnlyGrid))) return false;

		CellIdOnlyGrid.Initialized(Stores);
		TestEqual(TEXT("CellIdOnlyGrid reports expected TotalCells"),
			CellIdOnlyGrid.GetTotalCells(), TestCellWidth * TestCellWidth);
		TestEqual(TEXT("CellIdOnlyGrid allocates zero local buffers on Initialized"),
			CellIdOnlyGrid.GetLocalGridBufferElementCount(), 0);

		CellIdOnlyGrid.UpdateCellIds(Stores);
		TestEqual(TEXT("UpdateCellIds writes store 0 row 0 cell id"),
			CellIdsOf(Stores[0])[0].ValueInt32, ExpectedCellId(FVector(0.0, 0.0, 0.0)));
		TestEqual(TEXT("UpdateCellIds writes store 0 row 2 cell id"),
			CellIdsOf(Stores[0])[2].ValueInt32, ExpectedCellId(FVector(-500.0, 250.0, 0.0)));
		TestEqual(TEXT("UpdateCellIds writes store 1 row 1 cell id"),
			CellIdsOf(Stores[1])[1].ValueInt32, ExpectedCellId(FVector(2000.0, -1000.0, 0.0)));
		TestEqual(TEXT("UpdateCellIds keeps GridCounts empty (lazy)"),
			CellIdOnlyGrid.GetGridCounts().Num(), 0);
		TestEqual(TEXT("UpdateCellIds keeps GridOffsets empty (lazy)"),
			CellIdOnlyGrid.GetGridOffsets().Num(), 0);
		TestEqual(TEXT("UpdateCellIds keeps OccupiedCells empty"),
			CellIdOnlyGrid.GetOccupiedCells().Num(), 0);
		TestEqual(TEXT("UpdateCellIds allocates zero local grid buffers"),
			CellIdOnlyGrid.GetLocalGridBufferElementCount(), 0);

		// Calling full build allocates lazily; re-initializing resets back to zero local buffers.
		CellIdOnlyGrid.UpdateSpatialGridSystem(Stores);
		TestEqual(TEXT("Full build allocates GridCounts lazily"),
			CellIdOnlyGrid.GetGridCounts().Num(), TestCellWidth * TestCellWidth);
		CellIdOnlyGrid.Initialized(Stores);
		TestEqual(TEXT("Re-init resets local grid buffers back to lazy empty"),
			CellIdOnlyGrid.GetLocalGridBufferElementCount(), 0);
	}

	// 2. Reflection property lookup & HasMatchingConfig checks.
	{
		FStructProperty* NavGridProp = FindFProperty<FStructProperty>(
			FFluxPrimeNavigationSystem::StaticStruct(), TEXT("SpatialGridSystem"));
		FStructProperty* BoidsGridProp = FindFProperty<FStructProperty>(
			FFluxPrimeBoidsSystem::StaticStruct(), TEXT("SpatialGridSystem"));

		TestNotNull(TEXT("Navigation exposes reflected SpatialGridSystem property"), NavGridProp);
		TestNotNull(TEXT("Boids exposes reflected SpatialGridSystem property"), BoidsGridProp);
		if (NavGridProp && BoidsGridProp)
		{
			TestEqual(TEXT("Navigation SpatialGridSystem property type matches"),
				NavGridProp->Struct.Get(), FFluxPrimeSpatialGridSystem::StaticStruct());
			TestEqual(TEXT("Boids SpatialGridSystem property type matches"),
				BoidsGridProp->Struct.Get(), FFluxPrimeSpatialGridSystem::StaticStruct());
		}

		FFluxPrimeSpatialGridSystem GridA;
		FFluxPrimeSpatialGridSystem GridB;
		if (!TestTrue(TEXT("GridA configured"), ConfigureDefaultTestGrid(GridA))) return false;
		if (!TestTrue(TEXT("GridB configured"), ConfigureDefaultTestGrid(GridB))) return false;
		TestTrue(TEXT("Identical grid configs match"), GridA.HasMatchingConfig(GridB));

		FFluxPrimeSpatialGridSystem DiffCellSize = GridB;
		FindFProperty<FFloatProperty>(FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("CellSize"))
			->SetPropertyValue_InContainer(&DiffCellSize, 150.0f);
		TestFalse(TEXT("Different CellSize fails HasMatchingConfig"), GridA.HasMatchingConfig(DiffCellSize));

		FFluxPrimeSpatialGridSystem DiffOrigin = GridB;
		*FindFProperty<FStructProperty>(FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("Origin"))
			->ContainerPtrToValuePtr<FVector>(&DiffOrigin) = FVector(-5000.0, -10000.0, 0.0);
		TestFalse(TEXT("Different Origin fails HasMatchingConfig"), GridA.HasMatchingConfig(DiffOrigin));

		FFluxPrimeSpatialGridSystem DiffWidth = GridB;
		FindFProperty<FIntProperty>(FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("CellWidth"))
			->SetPropertyValue_InContainer(&DiffWidth, 100);
		TestFalse(TEXT("Different CellWidth fails HasMatchingConfig"), GridA.HasMatchingConfig(DiffWidth));

		FFluxPrimeSpatialGridSystem DiffHeight = GridB;
		FindFProperty<FIntProperty>(FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("CellHeight"))
			->SetPropertyValue_InContainer(&DiffHeight, 100);
		TestFalse(TEXT("Different CellHeight fails HasMatchingConfig"), GridA.HasMatchingConfig(DiffHeight));

		FFluxPrimeSpatialGridSystem DiffTag = GridB;
		GetTagConfig(DiffTag)->EntityDataLocationConfig.EntityDataTag = TAG_SpatialGridTestAltLocation;
		TestFalse(TEXT("Different DataTagConfig fails HasMatchingConfig"), GridA.HasMatchingConfig(DiffTag));
	}

	// 3, 4 & 5. Shared pre-Movement build, consumer skip, automatic invalidation rebuilds, and unbind parity.
	{
		TArray<FFluxPrimeArchetypeDataStore> SharedStores;
		TArray<FFluxPrimeArchetypeDataStore> RefStores;
		TestTrue(TEXT("Shared store 0 created"), AddGridStore(SharedStores, 4));
		TestTrue(TEXT("Shared store 1 created"), AddGridStore(SharedStores, 2));
		TestTrue(TEXT("Ref store 0 created"), AddGridStore(RefStores, 4));
		TestTrue(TEXT("Ref store 1 created"), AddGridStore(RefStores, 2));

		auto SyncRefFromShared = [&]()
		{
			for (int32 StoreIdx = 0; StoreIdx < SharedStores.Num(); ++StoreIdx)
			{
				const int32 Active = SharedStores[StoreIdx].GetActiveEntityCount();
				RefStores[StoreIdx].SetActiveEntityCount(Active);
				FVector* SrcLoc = LocationsOf(SharedStores[StoreIdx]);
				FVector* DstLoc = LocationsOf(RefStores[StoreIdx]);
				for (int32 Row = 0; Row < SharedStores[StoreIdx].GetTotalEntityCount(); ++Row)
				{
					DstLoc[Row] = SrcLoc[Row];
				}
			}
		};

		LocationsOf(SharedStores[0])[0] = FVector(0.0, 0.0, 0.0);
		LocationsOf(SharedStores[0])[1] = FVector(25.0, 10.0, 0.0);
		LocationsOf(SharedStores[0])[2] = FVector(150.0, 0.0, 0.0);
		LocationsOf(SharedStores[0])[3] = FVector(800.0, -400.0, 0.0);
		LocationsOf(SharedStores[1])[0] = FVector(15.0, 5.0, 0.0);
		LocationsOf(SharedStores[1])[1] = FVector(800.0, -400.0, 0.0);
		SyncRefFromShared();

		FFluxPrimeSpatialGridSystem NavGrid;
		FFluxPrimeSpatialGridSystem BoidsGrid;
		FFluxPrimeSpatialGridSystem StandaloneGrid;
		if (!TestTrue(TEXT("NavGrid configured"), ConfigureDefaultTestGrid(NavGrid))) return false;
		if (!TestTrue(TEXT("BoidsGrid configured"), ConfigureDefaultTestGrid(BoidsGrid))) return false;
		if (!TestTrue(TEXT("StandaloneGrid configured"), ConfigureDefaultTestGrid(StandaloneGrid))) return false;

		NavGrid.Initialized(SharedStores);
		BoidsGrid.Initialized(SharedStores);
		StandaloneGrid.Initialized(RefStores);

		TSharedPtr<FFluxPrimeSharedSpatialGridState> SharedState = MakeShared<FFluxPrimeSharedSpatialGridState>();
		NavGrid.BindSharedGrid(SharedState, true);
		BoidsGrid.BindSharedGrid(SharedState, false);

		TestTrue(TEXT("NavGrid reports shared state"), NavGrid.IsUsingSharedGrid() && NavGrid.DoesPromoteCellIdsToFullBuild());
		TestTrue(TEXT("BoidsGrid reports shared consumer state"), BoidsGrid.IsUsingSharedGrid() && !BoidsGrid.DoesPromoteCellIdsToFullBuild());
		TestEqual(TEXT("Shared state defers allocation before first build"), SharedState->GridCounts.Num(), 0);
		TestEqual(TEXT("NavGrid local buffers stay empty"), NavGrid.GetLocalGridBufferElementCount(), 0);
		TestEqual(TEXT("BoidsGrid local buffers stay empty"), BoidsGrid.GetLocalGridBufferElementCount(), 0);

		// Frame N: Navigation calls UpdateCellIds -> promoted to full shared build; Boids skips rebuild.
		GFrameCounter = 1000;
		NavGrid.UpdateCellIds(SharedStores);
		TestEqual(TEXT("Promoted UpdateCellIds runs 1 shared build"), SharedState->BuildCount, uint64(1));
		TestEqual(TEXT("Promoted UpdateCellIds records 0 skips"), SharedState->SharedSkipCount, uint64(0));
		TestEqual(TEXT("Promoted UpdateCellIds writes EntityDataCellId"),
			CellIdsOf(SharedStores[0])[3].ValueInt32, ExpectedCellId(FVector(800.0, -400.0, 0.0)));
		TestEqual(TEXT("NavGrid keeps zero local buffers after promoted build"),
			NavGrid.GetLocalGridBufferElementCount(), 0);

		BoidsGrid.UpdateSpatialGridSystem(SharedStores);
		TestEqual(TEXT("Boids consumer skips redundant rebuild on matching frame/counts/generation"),
			SharedState->BuildCount, uint64(1));
		TestEqual(TEXT("Boids consumer increments SharedSkipCount"), SharedState->SharedSkipCount, uint64(1));
		TestEqual(TEXT("BoidsGrid keeps zero local buffers after shared skip"),
			BoidsGrid.GetLocalGridBufferElementCount(), 0);

		StandaloneGrid.UpdateSpatialGridSystem(RefStores);
		VerifyGridParity(*this, TEXT("Shared skip frame 1000"), BoidsGrid, StandaloneGrid, 6);

		// Compaction trigger on same frame: CompactionGeneration bumps -> Boids automatically rebuilds.
		SharedStores[0].SwapManualBuffer(0, 3);
		SyncRefFromShared();
		BoidsGrid.UpdateSpatialGridSystem(SharedStores);
		TestEqual(TEXT("CompactionGeneration change forces automatic rebuild"), SharedState->BuildCount, uint64(2));
		TestEqual(TEXT("Compaction rebuild does not increment skip count"), SharedState->SharedSkipCount, uint64(1));
		StandaloneGrid.UpdateSpatialGridSystem(RefStores);
		VerifyGridParity(*this, TEXT("After compaction rebuild"), BoidsGrid, StandaloneGrid, 6);

		// Active-count trigger on same frame (despawn/spawn without compaction): Boids automatically rebuilds.
		SharedStores[0].SetActiveEntityCount(3);
		SyncRefFromShared();
		BoidsGrid.UpdateSpatialGridSystem(SharedStores);
		TestEqual(TEXT("ActiveEntityCount change forces automatic rebuild"), SharedState->BuildCount, uint64(3));
		TestEqual(TEXT("ActiveEntityCount rebuild does not increment skip count"), SharedState->SharedSkipCount, uint64(1));
		StandaloneGrid.UpdateSpatialGridSystem(RefStores);
		VerifyGridParity(*this, TEXT("After active count change"), BoidsGrid, StandaloneGrid, 5);

		// Frame advance without Navigation running: Boids detects stale GFrameCounter and rebuilds.
		GFrameCounter = 1001;
		LocationsOf(SharedStores[0])[1] = FVector(3200.0, 1400.0, 0.0);
		SyncRefFromShared();
		BoidsGrid.UpdateSpatialGridSystem(SharedStores);
		TestEqual(TEXT("Frame advance without producer forces consumer rebuild"), SharedState->BuildCount, uint64(4));
		TestEqual(TEXT("Consumer rebuild updates CellId buffer too"),
			CellIdsOf(SharedStores[0])[1].ValueInt32, ExpectedCellId(FVector(3200.0, 1400.0, 0.0)));
		StandaloneGrid.UpdateSpatialGridSystem(RefStores);
		VerifyGridParity(*this, TEXT("Frame 1001 consumer fallback rebuild"), BoidsGrid, StandaloneGrid, 5);

		// Next frame with Navigation running first: producer rebuilds once, consumer skips again.
		GFrameCounter = 1002;
		LocationsOf(SharedStores[1])[0] = FVector(-2500.0, 3100.0, 0.0);
		SyncRefFromShared();
		NavGrid.UpdateCellIds(SharedStores);
		BoidsGrid.UpdateSpatialGridSystem(SharedStores);
		TestEqual(TEXT("Frame 1002 producer builds once"), SharedState->BuildCount, uint64(5));
		TestEqual(TEXT("Frame 1002 consumer skips rebuild"), SharedState->SharedSkipCount, uint64(2));
		StandaloneGrid.UpdateSpatialGridSystem(RefStores);
		VerifyGridParity(*this, TEXT("Frame 1002 shared skip"), BoidsGrid, StandaloneGrid, 5);

		// Unbind fallback: BoidsGrid falls back to local buffers and matches standalone parity.
		BoidsGrid.UnbindSharedGrid();
		TestFalse(TEXT("BoidsGrid reports unbound after UnbindSharedGrid"), BoidsGrid.IsUsingSharedGrid());
		LocationsOf(SharedStores[0])[0] = FVector(4100.0, -2900.0, 0.0);
		SyncRefFromShared();
		BoidsGrid.UpdateSpatialGridSystem(SharedStores);
		TestEqual(TEXT("Unbound BoidsGrid does not increment shared BuildCount"), SharedState->BuildCount, uint64(5));
		TestTrue(TEXT("Unbound BoidsGrid lazily allocates local buffers"),
			BoidsGrid.GetLocalGridBufferElementCount() > 0);
		StandaloneGrid.UpdateSpatialGridSystem(RefStores);
		VerifyGridParity(*this, TEXT("Unbound standalone parity"), BoidsGrid, StandaloneGrid, 5);
	}

	return true;
}
#endif
