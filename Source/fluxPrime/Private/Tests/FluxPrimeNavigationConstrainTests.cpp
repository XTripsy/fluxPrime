#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Detour/DetourNavMeshBuilder.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Generics/Systems/Navigation/FluxPrimeNavigationSystem.h"
#include "NativeGameplayTags.h"
#include "UObject/Package.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_NavConstrainLocation, "FluxPrime.Tests.NavigationConstrain.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_NavConstrainSize, "FluxPrime.Tests.NavigationConstrain.Size");

namespace
{
struct FTestableNavigationConstrainSystem : FFluxPrimeNavigationSystem
{
	void SetupForConstrainTest(const TArray<FFluxPrimeArchetypeDataStore>& Stores,
		const bool bEnableConstrain = true,
		const float MovementThreshold = 10.0f,
		const float ProjectionSizeMultiplier = 1.5f)
	{
		TArray<int16> LocationIDs;
		TArray<int16> SizeIDs;
		LocationIDs.Reserve(Stores.Num());
		SizeIDs.Reserve(Stores.Num());

		for (const FFluxPrimeArchetypeDataStore& Store : Stores)
		{
			LocationIDs.Add(Store.GetDataID(TAG_NavConstrainLocation));
			SizeIDs.Add(Store.GetDataID(TAG_NavConstrainSize));
		}

		ConfigureConstrainTestBuffers(LocationIDs, SizeIDs);
		ConfigureConstrainSettings(bEnableConstrain, MovementThreshold, ProjectionSizeMultiplier);
		InitializeConstrainCaches(Stores);
	}

	void SetThresholdForTest(const float MovementThreshold)
	{
		ConfigureConstrainSettings(true, MovementThreshold, 1.5f);
	}

	void SetConstrainEnabledForTest(const bool bEnableConstrain, const float MovementThreshold = 10.0f)
	{
		ConfigureConstrainSettings(bEnableConstrain, MovementThreshold, 1.5f);
	}

	void SeedCacheEntry(const int32 ArchetypeIndex, const int32 RowIndex,
		const NavNodeRef Poly, const FVector& Position)
	{
		SetCachedConstrainEntry(ArchetypeIndex, RowIndex, Poly, Position);
	}

	template <typename TIdentityProbe, typename TProjectProbe>
	void RunConstrainWithProbes(TArray<FFluxPrimeArchetypeDataStore>& Stores,
		TIdentityProbe&& IdentityProbe,
		TProjectProbe&& ProjectProbe)
	{
		ConstrainLocationsToNavMeshWithProbes(
			Stores,
			Forward<TIdentityProbe>(IdentityProbe),
			Forward<TProjectProbe>(ProjectProbe));
	}

	bool InitializeDetourForTest(dtNavMesh* NavMesh, ARecastNavMesh* InRecastNavMesh)
	{
		RecastNavMesh = InRecastNavMesh;
		return Detour.Initialize(NavMesh, 64, 32);
	}

	void ResetDetourForTest()
	{
		Detour.Reset();
		RecastNavMesh = nullptr;
	}

	bool RunRealIsProjectionIdentity(const NavNodeRef Poly, const FVector& Point, const FVector& Extent)
	{
		return IsProjectionIdentity(Poly, Point, Extent);
	}

	bool ProjectWithDetourQuery(const FVector& Point, FNavLocation& OutProjected, const FVector& Extent)
	{
		dtNavMeshQuery* Query = Detour.GetQuery();
		if (!Query) return false;

		dtReal Center[3];
		UnrealToRecast(Point, Center);
		const dtReal Extents[3] = { Extent.X, Extent.Z, Extent.Y };

		dtPolyRef NearestRef = INVALID_NAVNODEREF;
		dtReal NearestPt[3] = { 0.0, 0.0, 0.0 };
		dtQueryFilter QueryFilter;

		const dtStatus Status = Query->findNearestPoly(Center, Extents, &QueryFilter, &NearestRef, NearestPt);
		if (dtStatusFailed(Status) || NearestRef == INVALID_NAVNODEREF) return false;

		OutProjected.NodeRef = NearestRef;
		OutProjected.Location = RecastToUnreal(NearestPt);
		return true;
	}
};

TArray<FFluxPrimeArchetypeDataStore> MakeConstrainTestStores(const int32 Capacity, const int32 ActiveCount)
{
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	Stores[0].SetTotalEntityCount(Capacity);
	Stores[0].SetActiveEntityCount(ActiveCount);
	Stores[0].AddBuffer(TAG_NavConstrainLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), Capacity);
	Stores[0].AddBuffer(TAG_NavConstrainSize, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), Capacity);

	FVector* Locations = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_NavConstrainLocation)));
	FFluxPrimeWrapperInt16* Sizes = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_NavConstrainSize)));
	for (int32 i = 0; i < Capacity; ++i)
	{
		Locations[i] = FVector::ZeroVector;
		Sizes[i].ValueInt16 = 34;
	}

	return Stores;
}

FVector* GetLocations(FFluxPrimeArchetypeDataStore& Store)
{
	return reinterpret_cast<FVector*>(Store.GetRawBufferData(Store.GetDataID(TAG_NavConstrainLocation)));
}

/**
 * Builds a single-tile Detour navmesh with two adjacent walkable quads at Z = 0 in Unreal coords:
 *   Poly 0: X in [0, 200],   Y in [0, 200]
 *   Poly 1: X in [200, 400], Y in [0, 200]
 */
dtNavMesh* MakeTwoPolyDetourNavMesh()
{
	// Recast coords: rx = -ux, ry = uz, rz = -uy; bmin = (-400, 0, -200), cs = 10, ch = 10.
	const unsigned short Verts[6 * 3] =
	{
		0,  0, 0,   // v0: Recast (-400, 0, -200) -> Unreal (400, 200, 0)
		20, 0, 0,   // v1: Recast (-200, 0, -200) -> Unreal (200, 200, 0)
		40, 0, 0,   // v2: Recast (   0, 0, -200) -> Unreal (  0, 200, 0)
		0,  0, 20,  // v3: Recast (-400, 0,    0) -> Unreal (400,   0, 0)
		20, 0, 20,  // v4: Recast (-200, 0,    0) -> Unreal (200,   0, 0)
		40, 0, 20   // v5: Recast (   0, 0,    0) -> Unreal (  0,   0, 0)
	};

	const unsigned short NoNeighbor = 0xffff;
	const unsigned short Polys[2 * 2 * 4] =
	{
		// Poly 0 (Unreal X [0..200], Y [0..200]): verts + neighbor indices
		1, 2, 5, 4,   NoNeighbor, NoNeighbor, NoNeighbor, 1,
		// Poly 1 (Unreal X [200..400], Y [0..200]): verts + neighbor indices
		0, 1, 4, 3,   NoNeighbor, 0, NoNeighbor, NoNeighbor
	};

	const unsigned short PolyFlags[2] = { 1, 1 };
	const unsigned char PolyAreas[2] = { 1, 1 };

	dtNavMeshCreateParams Params;
	FMemory::Memzero(&Params, sizeof(Params));
	Params.verts = Verts;
	Params.vertCount = 6;
	Params.polys = Polys;
	Params.polyFlags = PolyFlags;
	Params.polyAreas = PolyAreas;
	Params.polyCount = 2;
	Params.nvp = 4;

	Params.bmin[0] = -400.0;
	Params.bmin[1] = 0.0;
	Params.bmin[2] = -200.0;
	Params.bmax[0] = 0.0;
	Params.bmax[1] = 200.0;
	Params.bmax[2] = 0.0;

	Params.walkableHeight = 144.0;
	Params.walkableRadius = 34.0;
	Params.walkableClimb = 40.0;
	Params.cs = 10.0;
	Params.ch = 10.0;
	Params.buildBvTree = true;

	unsigned char* TileData = nullptr;
	int TileDataSize = 0;
	if (!dtCreateNavMeshData(&Params, &TileData, &TileDataSize))
	{
		return nullptr;
	}

	dtNavMesh* NavMesh = dtAllocNavMesh();
	if (!NavMesh)
	{
		dtFree(TileData, DT_ALLOC_PERM_TILE_DATA);
		return nullptr;
	}

	if (dtStatusFailed(NavMesh->init(TileData, TileDataSize, DT_TILE_FREE_DATA)))
	{
		dtFree(TileData, DT_ALLOC_PERM_TILE_DATA);
		dtFreeNavMesh(NavMesh);
		return nullptr;
	}

	return NavMesh;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNavigationConstrainGateTest, "FluxPrime.High.NavigationConstrainGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNavigationConstrainGateTest::RunTest(const FString& Parameters)
{
	TArray<FFluxPrimeArchetypeDataStore> Stores = MakeConstrainTestStores(4, 2);
	FVector* Locations = GetLocations(Stores[0]);
	Locations[0] = FVector(100.0f, 50.0f, 15.0f);
	Locations[1] = FVector(500.0f, 50.0f, 25.0f);

	FTestableNavigationConstrainSystem System;
	System.SetupForConstrainTest(Stores, true, 10.0f);

	// Seed an inactive tail slot to verify it gets invalidated by the pass.
	System.SeedCacheEntry(0, 3, NavNodeRef(999), FVector(1.0f, 2.0f, 3.0f));

	const NavNodeRef PolyA = NavNodeRef(101);
	const NavNodeRef PolyB = NavNodeRef(202);

	int32 IdentityCalls = 0;
	int32 ProjectCalls = 0;
	bool bIdentityResult = true;
	bool bProjectResult = true;
	NavNodeRef NextProjectPoly = PolyA;
	FVector ProjectClampOffset = FVector::ZeroVector;

	auto ResetProbeCounts = [&]()
	{
		IdentityCalls = 0;
		ProjectCalls = 0;
	};

	auto IdentityProbe = [&](const NavNodeRef CachedPoly, const FVector& Point, const FVector& Extent) -> bool
	{
		++IdentityCalls;
		return bIdentityResult;
	};

	auto ProjectProbe = [&](const FVector& Point, FNavLocation& OutProjected, const FVector& Extent) -> bool
	{
		++ProjectCalls;
		if (!bProjectResult) return false;
		OutProjected.NodeRef = NextProjectPoly;
		OutProjected.Location = Point + ProjectClampOffset;
		return true;
	};

	// 1. Cold cache: both active agents bypass Stage 1 and Stage 2 and go straight to Stage 3.
	ResetProbeCounts();
	System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);

	TestEqual(TEXT("Cold pass invokes no identity probe"), IdentityCalls, 0);
	TestEqual(TEXT("Cold pass projects both active agents"), ProjectCalls, 2);
	TestEqual(TEXT("Cold pass records zero threshold skips"), System.GetLastConstrainStats().ThresholdSkipCount, uint64(0));
	TestEqual(TEXT("Cold pass records zero identity hits"), System.GetLastConstrainStats().IdentityHitCount, uint64(0));
	TestEqual(TEXT("Cold pass records two full projections"), System.GetLastConstrainStats().FullProjectCount, uint64(2));
	TestEqual(TEXT("Cold pass populates row 0 poly cache"), System.GetCachedConstrainPoly(0, 0), PolyA);
	TestTrue(TEXT("Cold pass populates row 0 position cache"), System.GetCachedConstrainPosition(0, 0).Equals(FVector(100.0f, 50.0f, 15.0f)));
	TestEqual(TEXT("Inactive tail slot is cleared to INVALID_NAVNODEREF"), System.GetCachedConstrainPoly(0, 3), INVALID_NAVNODEREF);

	// 2. Stationary skip (Stage 1): zero movement skips both Detour checks.
	ResetProbeCounts();
	System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);

	TestEqual(TEXT("Stationary pass invokes zero identity probes"), IdentityCalls, 0);
	TestEqual(TEXT("Stationary pass invokes zero full projections"), ProjectCalls, 0);
	TestEqual(TEXT("Stationary pass records two threshold skips"), System.GetLastConstrainStats().ThresholdSkipCount, uint64(2));
	TestEqual(TEXT("Stationary pass records zero identity hits"), System.GetLastConstrainStats().IdentityHitCount, uint64(0));
	TestEqual(TEXT("Stationary pass records zero full projections"), System.GetLastConstrainStats().FullProjectCount, uint64(0));

	// 3. Slow-drift threshold exhaustion: row 0 drifts +3 cm/frame while row 1 stays stationary.
	//    Threshold is 10 cm, so 3 cm, 6 cm, and 9 cm MUST skip WITHOUT moving positionCache.
	const FVector InitialAnchor = System.GetCachedConstrainPosition(0, 0);
	for (int32 Step = 1; Step <= 3; ++Step)
	{
		Locations[0].X += 3.0f;
		ResetProbeCounts();
		System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);

		TestEqual(TEXT("Sub-threshold drift invokes zero identity probes"), IdentityCalls, 0);
		TestEqual(TEXT("Sub-threshold drift invokes zero full projections"), ProjectCalls, 0);
		TestEqual(TEXT("Sub-threshold drift skips both rows via Stage 1"), System.GetLastConstrainStats().ThresholdSkipCount, uint64(2));
		TestTrue(TEXT("Stage 1 skip does not refresh positionCache (prevents unbounded slow drift)"),
			System.GetCachedConstrainPosition(0, 0).Equals(InitialAnchor));
	}

	// 4. Step 4 pushes row 0 to +12 cm (> 10 cm threshold) while still on cached PolyA -> Stage 2 hit & re-anchor.
	Locations[0].X += 3.0f; // 112.0f
	bIdentityResult = true;
	ResetProbeCounts();
	System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);

	TestEqual(TEXT("Threshold exhaustion invokes identity probe once for row 0"), IdentityCalls, 1);
	TestEqual(TEXT("Identity hit avoids full ProjectPoint"), ProjectCalls, 0);
	TestEqual(TEXT("Stationary row 1 still hits Stage 1"), System.GetLastConstrainStats().ThresholdSkipCount, uint64(1));
	TestEqual(TEXT("Moved row 0 records one Stage 2 identity hit"), System.GetLastConstrainStats().IdentityHitCount, uint64(1));
	TestEqual(TEXT("Zero full projections on Stage 2 hit"), System.GetLastConstrainStats().FullProjectCount, uint64(0));
	TestTrue(TEXT("Stage 2 identity hit re-anchors positionCache to current location"),
		System.GetCachedConstrainPosition(0, 0).Equals(FVector(112.0f, 50.0f, 15.0f)));

	// Very next +3 cm step (115.0f) is within 10 cm of the new 112.0f anchor -> Stage 1 skip again!
	Locations[0].X += 3.0f;
	ResetProbeCounts();
	System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);
	TestEqual(TEXT("Post-reanchor sub-threshold step hits Stage 1"), System.GetLastConstrainStats().ThresholdSkipCount, uint64(2));
	TestEqual(TEXT("Post-reanchor sub-threshold step invokes zero probes"), IdentityCalls + ProjectCalls, 0);

	// 5. Boundary-crossing fallback (Stage 3): row 0 exits cached poly beyond threshold -> Identity miss -> ProjectPoint clamps XY & preserves Z.
	Locations[0] = FVector(130.0f, 50.0f, 15.0f);
	bIdentityResult = false;
	bProjectResult = true;
	NextProjectPoly = PolyB;
	ProjectClampOffset = FVector(-4.0f, 2.0f, 99.0f); // Z delta must be ignored by ConstrainLocationsToNavMesh.
	ResetProbeCounts();
	System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);

	TestEqual(TEXT("Boundary crossing invokes identity probe before fallback"), IdentityCalls, 1);
	TestEqual(TEXT("Identity miss falls back to full ProjectPoint"), ProjectCalls, 1);
	TestEqual(TEXT("Row 1 stationary skips via Stage 1"), System.GetLastConstrainStats().ThresholdSkipCount, uint64(1));
	TestEqual(TEXT("Boundary crossing records zero identity hits"), System.GetLastConstrainStats().IdentityHitCount, uint64(0));
	TestEqual(TEXT("Boundary crossing records one full projection"), System.GetLastConstrainStats().FullProjectCount, uint64(1));
	TestTrue(TEXT("Full projection clamps XY and preserves original Z"),
		Locations[0].Equals(FVector(126.0f, 52.0f, 15.0f)));
	TestEqual(TEXT("Full projection updates cached poly to new PolyB"), System.GetCachedConstrainPoly(0, 0), PolyB);
	TestTrue(TEXT("Full projection updates positionCache to clamped position"),
		System.GetCachedConstrainPosition(0, 0).Equals(FVector(126.0f, 52.0f, 15.0f)));

	// 6. Failed ProjectPoint fallback: location untouched, cache anchor NOT refreshed, retries next tick.
	Locations[0] = FVector(200.0f, 50.0f, 15.0f);
	bIdentityResult = false;
	bProjectResult = false;
	ProjectClampOffset = FVector::ZeroVector;
	ResetProbeCounts();
	System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);

	TestEqual(TEXT("Failed projection still increments FullProjectCount"), System.GetLastConstrainStats().FullProjectCount, uint64(1));
	TestTrue(TEXT("Failed projection leaves entity location untouched"), Locations[0].Equals(FVector(200.0f, 50.0f, 15.0f)));
	TestTrue(TEXT("Failed projection does not refresh positionCache"),
		System.GetCachedConstrainPosition(0, 0).Equals(FVector(126.0f, 52.0f, 15.0f)));

	// Next tick with same off-mesh position retries Stage 3 instead of skipping.
	bProjectResult = true;
	NextProjectPoly = PolyB;
	ResetProbeCounts();
	System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);
	TestEqual(TEXT("Off-mesh retry still invokes ProjectPoint"), ProjectCalls, 1);
	TestTrue(TEXT("Successful retry updates anchor"), System.GetCachedConstrainPosition(0, 0).Equals(FVector(200.0f, 50.0f, 15.0f)));

	// 7. Zero threshold: exact stationary hits Stage 1; tiny movement enters Stage 2.
	System.SetThresholdForTest(0.0f);
	bIdentityResult = true;
	ResetProbeCounts();
	System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);
	TestEqual(TEXT("Zero threshold skips exact stationary agents"), System.GetLastConstrainStats().ThresholdSkipCount, uint64(2));
	TestEqual(TEXT("Zero threshold stationary invokes zero probes"), IdentityCalls + ProjectCalls, 0);

	Locations[0].X += 0.5f;
	ResetProbeCounts();
	System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);
	TestEqual(TEXT("Zero threshold sends tiny movement to Stage 2 identity check"), System.GetLastConstrainStats().IdentityHitCount, uint64(1));
	TestEqual(TEXT("Zero threshold keeps unmoved row 1 in Stage 1"), System.GetLastConstrainStats().ThresholdSkipCount, uint64(1));
	System.SetThresholdForTest(10.0f);

	// 8. Post-compaction cache invalidation: unobserved SwapManualBuffer invalidates archetype cache automatically.
	Stores[0].SwapManualBuffer(0, 1);
	ResetProbeCounts();
	System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);

	TestEqual(TEXT("Unobserved compaction forces full projection for all active rows"), System.GetLastConstrainStats().FullProjectCount, uint64(2));
	TestEqual(TEXT("Unobserved compaction allows zero stale Stage 1 skips"), System.GetLastConstrainStats().ThresholdSkipCount, uint64(0));
	TestEqual(TEXT("Unobserved compaction allows zero stale Stage 2 hits"), System.GetLastConstrainStats().IdentityHitCount, uint64(0));

	// 9. Explicit OnRowSwapped compaction preserves survivor cache and invalidates deactivated slot.
	Stores[0].SwapManualBuffer(0, 1);
	Stores[0].SetActiveEntityCount(1);
	System.OnRowSwapped(0, 0, 1, &Stores[0]);
	ResetProbeCounts();
	System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);

	TestEqual(TEXT("Explicit OnRowSwapped keeps stationary survivor in Stage 1"), System.GetLastConstrainStats().ThresholdSkipCount, uint64(1));
	TestEqual(TEXT("Explicit OnRowSwapped avoids unnecessary full projection"), ProjectCalls, 0);
	TestEqual(TEXT("Explicit OnRowSwapped clears deactivated slot"), System.GetCachedConstrainPoly(0, 1), INVALID_NAVNODEREF);

	// 10. Cumulative stats, ResetConstrainStats, disabled flag, and null RecastNavMesh safety.
	TestTrue(TEXT("Cumulative stats accumulated across passes"),
		System.GetTotalConstrainStats().ThresholdSkipCount > 0
		&& System.GetTotalConstrainStats().IdentityHitCount > 0
		&& System.GetTotalConstrainStats().FullProjectCount > 0);

	System.ResetConstrainStats();
	TestEqual(TEXT("ResetConstrainStats clears last threshold skips"), System.GetLastConstrainStats().ThresholdSkipCount, uint64(0));
	TestEqual(TEXT("ResetConstrainStats clears total full projections"), System.GetTotalConstrainStats().FullProjectCount, uint64(0));

	System.SetConstrainEnabledForTest(false);
	ResetProbeCounts();
	System.RunConstrainWithProbes(Stores, IdentityProbe, ProjectProbe);
	TestEqual(TEXT("Disabled constrain skips all probes"), IdentityCalls + ProjectCalls, 0);
	TestEqual(TEXT("Disabled constrain reports zero stats"), System.GetLastConstrainStats().FullProjectCount, uint64(0));

	// Public ConstrainLocationsToNavMesh with null RecastNavMesh still syncs compaction invalidation safely.
	System.SetConstrainEnabledForTest(true);
	Stores[0].SwapManualBuffer(0, 1);
	System.ConstrainLocationsToNavMesh(Stores);
	TestEqual(TEXT("Public ConstrainLocationsToNavMesh invalidates cache on compaction even when RecastNavMesh is null"),
		System.GetCachedConstrainPoly(0, 0), INVALID_NAVNODEREF);
	TestEqual(TEXT("Public ConstrainLocationsToNavMesh resets LastConstrainStats on null RecastNavMesh"),
		System.GetLastConstrainStats().ThresholdSkipCount + System.GetLastConstrainStats().IdentityHitCount + System.GetLastConstrainStats().FullProjectCount,
		uint64(0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNavigationConstrainDetourGeometryTest, "FluxPrime.High.NavigationConstrainDetourGeometry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNavigationConstrainDetourGeometryTest::RunTest(const FString& Parameters)
{
	dtNavMesh* NavMesh = MakeTwoPolyDetourNavMesh();
	if (!TestNotNull(TEXT("Two-polygon Detour navmesh is constructible"), NavMesh)) return false;

	ARecastNavMesh* DummyRecast = NewObject<ARecastNavMesh>(GetTransientPackage());
	if (!TestNotNull(TEXT("Transient ARecastNavMesh is constructible"), DummyRecast))
	{
		dtFreeNavMesh(NavMesh);
		return false;
	}

	TArray<FFluxPrimeArchetypeDataStore> Stores = MakeConstrainTestStores(2, 1);
	FVector* Locations = GetLocations(Stores[0]);
	Locations[0] = FVector(50.0f, 100.0f, 12.0f);

	FTestableNavigationConstrainSystem System;
	System.SetupForConstrainTest(Stores, true, 10.0f);
	if (!TestTrue(TEXT("Detour query initializes against two-polygon navmesh"), System.InitializeDetourForTest(NavMesh, DummyRecast)))
	{
		dtFreeNavMesh(NavMesh);
		return false;
	}

	auto RunRealDetourConstrain = [&]()
	{
		System.RunConstrainWithProbes(
			Stores,
			[&System](const NavNodeRef CachedPoly, const FVector& Point, const FVector& Extent)
			{
				return System.RunRealIsProjectionIdentity(CachedPoly, Point, Extent);
			},
			[&System](const FVector& Point, FNavLocation& OutProjected, const FVector& Extent)
			{
				return System.ProjectWithDetourQuery(Point, OutProjected, Extent);
			});
	};

	// 1. Cold start inside Poly 0 (X in [0..200], Y in [0..200]).
	RunRealDetourConstrain();
	const NavNodeRef Poly0 = System.GetCachedConstrainPoly(0, 0);
	TestTrue(TEXT("Cold start resolves a valid Detour poly ref"), Poly0 != INVALID_NAVNODEREF);
	TestEqual(TEXT("Cold start runs Stage 3 once"), System.GetLastConstrainStats().FullProjectCount, uint64(1));
	TestTrue(TEXT("In-poly cold start preserves XY and Z"), Locations[0].Equals(FVector(50.0f, 100.0f, 12.0f), 0.1f));

	// 2. Sub-threshold move (+5 cm) hits Stage 1 without refreshing anchor.
	Locations[0] = FVector(55.0f, 100.0f, 12.0f);
	RunRealDetourConstrain();
	TestEqual(TEXT("Sub-threshold move hits Stage 1"), System.GetLastConstrainStats().ThresholdSkipCount, uint64(1));
	TestTrue(TEXT("Sub-threshold move preserves prior anchor"),
		System.GetCachedConstrainPosition(0, 0).Equals(FVector(50.0f, 100.0f, 12.0f), 0.1f));

	// 3. Move +70 cm still inside Poly 0 -> real Detour IsProjectionIdentity returns true (Stage 2 hit, 0 full projections).
	Locations[0] = FVector(120.0f, 100.0f, 12.0f);
	RunRealDetourConstrain();
	TestEqual(TEXT("In-poly move past threshold hits Stage 2 via real Detour closestPointOnPoly"),
		System.GetLastConstrainStats().IdentityHitCount, uint64(1));
	TestEqual(TEXT("In-poly Stage 2 hit performs zero full projections"),
		System.GetLastConstrainStats().FullProjectCount, uint64(0));
	TestEqual(TEXT("In-poly Stage 2 hit keeps Poly 0"), System.GetCachedConstrainPoly(0, 0), Poly0);
	TestTrue(TEXT("In-poly Stage 2 hit re-anchors positionCache"),
		System.GetCachedConstrainPosition(0, 0).Equals(FVector(120.0f, 100.0f, 12.0f), 0.1f));

	// 4. Cross polygon boundary into Poly 1 (X = 250) -> real Detour IsProjectionIdentity fails -> Stage 3 updates poly cache to Poly 1.
	Locations[0] = FVector(250.0f, 100.0f, 12.0f);
	RunRealDetourConstrain();
	const NavNodeRef Poly1 = System.GetCachedConstrainPoly(0, 0);
	TestEqual(TEXT("Cross-poly move triggers Stage 3 full projection"), System.GetLastConstrainStats().FullProjectCount, uint64(1));
	TestEqual(TEXT("Cross-poly move records zero Stage 2 identity hits"), System.GetLastConstrainStats().IdentityHitCount, uint64(0));
	TestTrue(TEXT("Cross-poly move caches distinct neighbor poly ref"), Poly1 != INVALID_NAVNODEREF && Poly1 != Poly0);
	TestTrue(TEXT("Cross-poly move preserves valid on-mesh XY and Z"), Locations[0].Equals(FVector(250.0f, 100.0f, 12.0f), 0.1f));

	// 5. Push off-mesh past X = 400 edge (X = 430) -> real Detour IsProjectionIdentity fails -> Stage 3 clamps X back to 400 while preserving Z = 12.
	Locations[0] = FVector(430.0f, 100.0f, 12.0f);
	RunRealDetourConstrain();
	TestEqual(TEXT("Off-mesh excursion triggers Stage 3 projection"), System.GetLastConstrainStats().FullProjectCount, uint64(1));
	TestTrue(TEXT("Off-mesh excursion clamps XY back onto navmesh boundary while preserving Z"),
		Locations[0].Equals(FVector(400.0f, 100.0f, 12.0f), 0.5f));

	System.ResetDetourForTest();
	dtFreeNavMesh(NavMesh);
	return true;
}
#endif
