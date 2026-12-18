#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Systems/FluxPrimeSnapshotSystem.h"
#include "Generics/Systems/FluxPrimeVisualInterpolationSystem.h"
#include "Generics/Systems/Navigation/FluxPrimeNavigationSystem.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InterpLocation, "FluxPrime.Tests.Interpolation.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InterpRotation, "FluxPrime.Tests.Interpolation.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InterpWaypoint, "FluxPrime.Tests.Interpolation.Waypoint");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InterpPrevLocation, "FluxPrime.Tests.Interpolation.PrevLocation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InterpPrevRotation, "FluxPrime.Tests.Interpolation.PrevRotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InterpSampleTime, "FluxPrime.Tests.Interpolation.SampleTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InterpInterval, "FluxPrime.Tests.Interpolation.Interval");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InterpArrivalTime, "FluxPrime.Tests.Interpolation.ArrivalTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InterpTargetRotation, "FluxPrime.Tests.Interpolation.TargetRotation");

namespace
{
struct FReplicatedInterpolationFixture
{
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	FFluxPrimeVisualInterpolationSystem System;

	FReplicatedInterpolationFixture()
	{
		Stores.SetNum(1);
		FFluxPrimeArchetypeDataStore& Store = Stores[0];
		Store.SetTotalEntityCount(4);
		Store.SetActiveEntityCount(1);

		Store.AddBuffer(TAG_InterpLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
		Store.AddBuffer(TAG_InterpRotation, TBaseStructure<FRotator>::Get(), sizeof(FRotator), 4);
		Store.AddBuffer(TAG_InterpWaypoint, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
		Store.AddBuffer(TAG_InterpPrevLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
		Store.AddBuffer(TAG_InterpPrevRotation, TBaseStructure<FRotator>::Get(), sizeof(FRotator), 4);
		Store.AddBuffer(TAG_InterpSampleTime, FFluxPrimeWrapperFloat::StaticStruct(),
			FFluxPrimeWrapperFloat::StaticStruct()->GetStructureSize(), 4);
		Store.AddBuffer(TAG_InterpInterval, FFluxPrimeWrapperFloat::StaticStruct(),
			FFluxPrimeWrapperFloat::StaticStruct()->GetStructureSize(), 4);
		Store.AddBuffer(TAG_InterpArrivalTime, FFluxPrimeWrapperFloat::StaticStruct(),
			FFluxPrimeWrapperFloat::StaticStruct()->GetStructureSize(), 4);
		Store.AddBuffer(TAG_InterpTargetRotation, TBaseStructure<FRotator>::Get(), sizeof(FRotator), 4);

		System.DataTagConfig.EntityDataLocationConfig = { TAG_InterpLocation, TBaseStructure<FVector>::Get() };
		System.DataTagConfig.EntityDataRotationConfig = { TAG_InterpRotation, TBaseStructure<FRotator>::Get() };
		System.DataTagConfig.EntityDataCurrentWaypointLocationConfig = { TAG_InterpWaypoint, TBaseStructure<FVector>::Get() };
		System.DataTagConfig.EntityDataSnapshotPrevLocationConfig = { TAG_InterpPrevLocation, TBaseStructure<FVector>::Get() };
		System.DataTagConfig.EntityDataSnapshotPrevRotationConfig = { TAG_InterpPrevRotation, TBaseStructure<FRotator>::Get() };
		System.DataTagConfig.EntityDataSnapshotSampleTimeConfig = { TAG_InterpSampleTime, FFluxPrimeWrapperFloat::StaticStruct() };
		System.DataTagConfig.EntityDataSnapshotIntervalConfig = { TAG_InterpInterval, FFluxPrimeWrapperFloat::StaticStruct() };
		System.DataTagConfig.EntityDataSnapshotConsumedTimeConfig = { TAG_InterpArrivalTime, FFluxPrimeWrapperFloat::StaticStruct() };
		System.DataTagConfig.EntityDataSnapshotTargetRotationConfig = { TAG_InterpTargetRotation, TBaseStructure<FRotator>::Get() };

		System.Initialized(Stores);
	}

	/** Mirrors FFluxPrimeCrowdsSnapshotSystem::OnSnapshotApplied, including the write order. */
	void ApplySample(const FVector& Target, float Yaw, float ServerTime)
	{
		const float previousServerTime = SampleTime().ValueFloat;

		Interval().ValueFloat = previousServerTime > 0.0f
			? FMath::Max(ServerTime - previousServerTime, 0.0f)
			: 0.0f;

		PrevLocation() = Waypoint();
		PrevRotation() = TargetRotation();

		Waypoint() = Target;
		TargetRotation() = FRotator(0.0f, Yaw, 0.0f);
		SampleTime().ValueFloat = ServerTime;
		ArrivalTime().ValueFloat = static_cast<float>(System.Now());
	}

	FVector& Location() { return reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_InterpLocation)))[0]; }
	FRotator& Rotation() { return reinterpret_cast<FRotator*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_InterpRotation)))[0]; }
	FVector& Waypoint() { return reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_InterpWaypoint)))[0]; }
	FVector& PrevLocation() { return reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_InterpPrevLocation)))[0]; }
	FRotator& PrevRotation() { return reinterpret_cast<FRotator*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_InterpPrevRotation)))[0]; }
	FFluxPrimeWrapperFloat& SampleTime() { return reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_InterpSampleTime)))[0]; }
	FFluxPrimeWrapperFloat& Interval() { return reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_InterpInterval)))[0]; }
	FFluxPrimeWrapperFloat& ArrivalTime() { return reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_InterpArrivalTime)))[0]; }
	FRotator& TargetRotation() { return reinterpret_cast<FRotator*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_InterpTargetRotation)))[0]; }
};
}

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InterpActiveClip, "FluxPrime.Tests.Interpolation.ActiveClip");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeReplicatedInterpolationTest, "FluxPrime.High.ReplicatedInterpolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeReplicatedInterpolationTest::RunTest(const FString& Parameters)
{
	FReplicatedInterpolationFixture Fixture;

	// First authoritative sample: there is no previous target, so it snaps into place.
	Fixture.ApplySample(FVector(100, 0, 0), 90.0f, 10.0f);
	Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);

	TestTrue(TEXT("First sample snaps to the authoritative position"),
		Fixture.Location().Equals(FVector(100, 0, 0)));
	TestEqual(TEXT("First sample adopts the wire yaw"), static_cast<float>(Fixture.Rotation().Yaw), 90.0f);
	TestEqual(TEXT("First sample records no window"), Fixture.Interval().ValueFloat, 0.0f);

	// Second sample: the window opens with the previous sample as its start.
	Fixture.ApplySample(FVector(200, 0, 0), 180.0f, 10.1f);
	Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);

	TestTrue(TEXT("An arriving sample does not snap the transform"),
		Fixture.Location().Equals(FVector(100, 0, 0)));
	TestTrue(TEXT("The previous sample becomes the window start"),
		Fixture.PrevLocation().Equals(FVector(100, 0, 0)));
	TestTrue(TEXT("The server spacing becomes the window length"),
		FMath::IsNearlyEqual(Fixture.Interval().ValueFloat, 0.1f, 1e-4f));

	Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);
	const FVector Partial = Fixture.Location();

	TestTrue(TEXT("Alpha interpolation moves part of the way"), Partial.X > 100.0f && Partial.X < 200.0f);
	TestTrue(TEXT("Yaw interpolates on the same alpha"),
		Fixture.Rotation().Yaw > 90.0f && Fixture.Rotation().Yaw < 180.0f);

	for (int32 Index = 0; Index < 16; ++Index)
	{
		Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);
	}

	TestTrue(TEXT("Once the window is consumed the transform reaches the target"),
		Fixture.Location().Equals(FVector(200, 0, 0)));
	TestTrue(TEXT("Yaw reaches the wire target"),
		FMath::IsNearlyEqual(static_cast<float>(Fixture.Rotation().Yaw), 180.0f, 0.01f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeInterpolationSteadyCadenceTest,
	"FluxPrime.High.InterpolationSteadyCadence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeInterpolationSteadyCadenceTest::RunTest(const FString& Parameters)
{
	FReplicatedInterpolationFixture Fixture;

	// The configuration we ship: 30 Hz snapshots on a 60 fps client. Every frame must advance by
	// roughly one server tick of travel. Before the fix, the arrival frame jumped a whole 33 ms
	// interval and the frames in between stalled, which is the choppiness reported in game.
	const float FrameDt = 1.0f / 60.0f;
	const float SampleDt = 1.0f / 30.0f;
	const float SampleSpacing = 10.0f;
	const float ExpectedPerFrame = SampleSpacing * (FrameDt / SampleDt);

	int32 SampleIndex = 0;
	float PreviousX = 0.0f;
	int32 MeasuredFrames = 0;

	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		if (Frame % 2 == 0 && SampleIndex < 60)
		{
			const float ServerTime = 10.0f + SampleIndex * SampleDt;
			Fixture.ApplySample(FVector(SampleIndex * SampleSpacing, 0.0f, 0.0f), 0.0f, ServerTime);
			++SampleIndex;
		}

		Fixture.System.ExecuteSystem(FrameDt, Fixture.Stores);

		// The first two frames establish the first window (which snaps), so measure after it.
		if (Frame >= 3)
		{
			const float Delta = Fixture.Location().X - PreviousX;
			TestTrue(*FString::Printf(TEXT("Frame %d advances"), Frame), Delta > 0.0f);
			TestTrue(*FString::Printf(TEXT("Frame %d does not jump (%.3f)"), Frame, Delta),
				Delta <= ExpectedPerFrame * 1.25f);
			++MeasuredFrames;
		}

		PreviousX = Fixture.Location().X;
	}

	TestTrue(TEXT("Most frames were measured"), MeasuredFrames > 110);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeInterpolationJitterTest,
	"FluxPrime.High.InterpolationJitter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeInterpolationJitterTest::RunTest(const FString& Parameters)
{
	FReplicatedInterpolationFixture Fixture;

	// Unreliable delivery bunches and delays arrivals, but server spacing stays fixed. The row may
	// lag or catch up; it must never move backwards or overshoot the newest sample.
	const float FrameDt = 1.0f / 60.0f;
	const float SampleDt = 1.0f / 30.0f;
	const float SampleSpacing = 10.0f;

	int32 SampleIndex = 0;
	float PreviousX = Fixture.Location().X;

	for (int32 Frame = 0; Frame < 180; ++Frame)
	{
		if (Frame % 7 == 0 || Frame % 11 == 0)
		{
			const float ServerTime = 10.0f + SampleIndex * SampleDt;
			Fixture.ApplySample(FVector(SampleIndex * SampleSpacing, 0.0f, 0.0f), 0.0f, ServerTime);
			++SampleIndex;
		}

		Fixture.System.ExecuteSystem(FrameDt, Fixture.Stores);

		const float X = Fixture.Location().X;
		TestTrue(*FString::Printf(TEXT("Frame %d never moves backwards"), Frame),
			X >= PreviousX - KINDA_SMALL_NUMBER);
		TestTrue(*FString::Printf(TEXT("Frame %d stays inside the current window"), Frame),
			X <= Fixture.Waypoint().X + KINDA_SMALL_NUMBER);
		PreviousX = X;
	}

	TestTrue(TEXT("Arrivals were delivered"), SampleIndex > 20);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeInterpolationDiscontinuityTest,
	"FluxPrime.High.InterpolationDiscontinuity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeInterpolationDiscontinuityTest::RunTest(const FString& Parameters)
{
	FReplicatedInterpolationFixture Fixture;
	auto& Store = Fixture.Stores[0];
	if (!Store.AddBuffer(TAG_InterpActiveClip, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 4))
		return false;
	auto& Clip = reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(Store.GetDataID(TAG_InterpActiveClip)))[0];
	Clip.ValueInt32 = 9;

	// Establish one steady window.
	Fixture.ApplySample(FVector(100, 0, 0), 0.0f, 10.0f);
	Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);
	Fixture.ApplySample(FVector(200, 0, 0), 0.0f, 10.033f);
	Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);

	// Idle row: a 20 second gap is far beyond MaxSampleGap, so it must snap, not slide for 20 s.
	Fixture.ApplySample(FVector(1500, 0, 0), 120.0f, 30.0f);
	Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);

	TestTrue(TEXT("A gap beyond MaxSampleGap snaps instead of sliding"),
		Fixture.Location().Equals(FVector(1500, 0, 0)));
	TestEqual(TEXT("Gap snaps yaw too"), Fixture.Rotation().Yaw, 120.0);
	TestEqual(TEXT("Transform snap preserves the active clip"), Clip.ValueInt32, 9);

	// Row reused by a spawn: the newest sample predates the one the row still holds.
	Clip.ValueInt32 = INDEX_NONE;
	Fixture.ApplySample(FVector(900, 0, 0), -90.0f, 5.0f);
	Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);

	TestTrue(TEXT("A backwards sample snaps to the authoritative position"),
		Fixture.Location().Equals(FVector(900, 0, 0)));
	TestEqual(TEXT("A snap leaves no window"), Fixture.Interval().ValueFloat, 0.0f);
	TestEqual(TEXT("Reuse adopts the new yaw"), Fixture.Rotation().Yaw, -90.0);
	TestEqual(TEXT("Interpolation cannot choose a clip on reuse"), Clip.ValueInt32, INDEX_NONE);

	// A continuous sample after the snap resumes normal interpolation from the snapped transform.
	Clip.ValueInt32 = 257;
	Fixture.ApplySample(FVector(1000, 0, 0), -30.0f, 5.033f);
	Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);

	TestTrue(TEXT("The snapped transform becomes the next window start"),
		Fixture.Location().Equals(FVector(900, 0, 0)));

	Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);
	const FVector Partial = Fixture.Location();

	TestTrue(TEXT("Interpolation resumes between the two samples"),
		Partial.X > 900.0f && Partial.X < 1000.0f);
	TestTrue(TEXT("Yaw resumes from the new occupant"), Fixture.Rotation().Yaw > -90.0 && Fixture.Rotation().Yaw < -30.0);
	TestEqual(TEXT("Partial transform interpolation leaves the clip discrete"), Clip.ValueInt32, 257);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeInterpolationValidationTest,
	"FluxPrime.High.InterpolationValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeInterpolationValidationTest::RunTest(const FString& Parameters)
{
	FFluxPrimeConfigurationView View;
	TArray<FFluxPrimeConfigDiagnostic> Diagnostics;

	FFluxPrimeVisualInterpolationSystem Unbound;
	Unbound.ValidateConfiguration(View, Diagnostics);

	if (!TestEqual(TEXT("An unbound tag config reports exactly one diagnostic"), Diagnostics.Num(), 1))
	{
		return false;
	}

	TestTrue(TEXT("The diagnostic names the tag config"),
		Diagnostics[0].Code == FName(TEXT("Interpolation.TagMissing")));
	TestEqual(TEXT("The diagnostic is client scoped"),
		static_cast<int32>(Diagnostics[0].Role), static_cast<int32>(EFluxPrimeConfigRole::Client));
	TestEqual(TEXT("The diagnostic is fatal"),
		static_cast<int32>(Diagnostics[0].Severity), static_cast<int32>(EFluxPrimeConfigSeverity::Error));

	FReplicatedInterpolationFixture Fixture;
	Diagnostics.Reset();
	Fixture.System.ValidateConfiguration(View, Diagnostics);

	TestEqual(TEXT("A fully bound tag config is silent"), Diagnostics.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCompactionSyncHooksTest,
	"FluxPrime.High.CompactionHooksSnapshotInterpNavigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCompactionSyncHooksTest::RunTest(const FString& Parameters)
{
	// 1. Visual interpolation reset on compaction prevents cross-map sliding after a server row swap.
	FReplicatedInterpolationFixture Fixture;
	Fixture.ApplySample(FVector(100, 0, 0), 0.0f, 10.0f);
	Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);
	Fixture.ApplySample(FVector(200, 0, 0), 90.0f, 10.1f);
	Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);

	// Simulate client compaction notification followed by relocated occupant at X=5000.
	Fixture.Waypoint() = FVector(5000, 0, 0);
	Fixture.TargetRotation() = FRotator(0.0f, 270.0f, 0.0f);
	Fixture.System.NotifyCompaction(Fixture.Stores);
	Fixture.System.ExecuteSystem(0.016f, Fixture.Stores);

	TestEqual(TEXT("Interpolation compaction generation increments"), Fixture.System.GetCompactionGeneration(), 1);
	TestTrue(TEXT("Compaction reset snaps row to authoritative target instead of lerping from old occupant"),
		Fixture.Location().Equals(FVector(5000, 0, 0)));
	TestEqual(TEXT("Compaction reset clears window interval"), Fixture.Interval().ValueFloat, 0.0f);
	TestTrue(TEXT("Compaction adopts the relocated yaw"),
		FMath::IsNearlyZero(FRotator::NormalizeAxis(Fixture.Rotation().Yaw - 270.0)));

	// 2. Navigation ConstrainPolyCache / ConstrainPositionCache sync & invalidation on compaction.
	struct FTestableNavCacheSystem : FFluxPrimeNavigationSystem
	{
		void Seed(int32 Archetype, int32 Row, NavNodeRef Poly, const FVector& Pos)
		{
			SetCachedConstrainEntry(Archetype, Row, Poly, Pos);
		}
	};

	TArray<FFluxPrimeArchetypeDataStore> NavStores;
	NavStores.SetNum(1);
	NavStores[0].SetTotalEntityCount(3);
	NavStores[0].SetActiveEntityCount(3);
	NavStores[0].AddBuffer(TAG_InterpLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 3);

	FTestableNavCacheSystem NavSystem;
	NavSystem.InitializeConstrainCaches(NavStores);
	NavSystem.Seed(0, 0, NavNodeRef(11), FVector(10.0f, 0.0f, 0.0f));
	NavSystem.Seed(0, 2, NavNodeRef(33), FVector(30.0f, 0.0f, 0.0f));

	// Explicit row swap: row 2 moves into row 0 and active count drops to 2.
	NavStores[0].SwapManualBuffer(0, 2);
	NavStores[0].SetActiveEntityCount(2);
	NavSystem.OnRowSwapped(0, 0, 2, &NavStores[0]);

	TestEqual(TEXT("Survivor poly cache moves to destination row 0"),
		NavSystem.GetCachedConstrainPoly(0, 0), NavNodeRef(33));
	TestTrue(TEXT("Survivor position cache moves to destination row 0"),
		NavSystem.GetCachedConstrainPosition(0, 0).Equals(FVector(30.0f, 0.0f, 0.0f)));
	TestEqual(TEXT("Deactivated tail slot 2 is invalidated"),
		NavSystem.GetCachedConstrainPoly(0, 2), INVALID_NAVNODEREF);

	// Unobserved SwapManualBuffer invalidates the archetype cache automatically on SyncCompactionConstrainCaches.
	NavStores[0].SwapManualBuffer(0, 1);
	NavSystem.SyncCompactionConstrainCaches(NavStores);
	TestEqual(TEXT("Unobserved datastore swap invalidates stale poly cache"),
		NavSystem.GetCachedConstrainPoly(0, 0), INVALID_NAVNODEREF);

	return true;
}
#endif
