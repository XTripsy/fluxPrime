#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Generics/Systems/FluxPrimeBoidsSystem.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Math/RandomStream.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "UObject/UnrealType.h"
#include <limits>

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_BoidsLocation, "FluxPrime.Tests.Boids.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_BoidsAcceleration, "FluxPrime.Tests.Boids.Acceleration");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_BoidsSize, "FluxPrime.Tests.Boids.Size");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_BoidsCell, "FluxPrime.Tests.Boids.Cell");

namespace
{
struct FBoidsFixture
{
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	FFluxPrimeBoidsSystem System;

	bool Initialize(int32 CountPerStore, float Weight = 2.0f)
	{
		for (int32 StoreIndex = 0; StoreIndex < 2; ++StoreIndex)
		{
			auto& Store = Stores.AddDefaulted_GetRef();
			if (!Store.AddBuffer(TAG_BoidsLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), CountPerStore)
				|| !Store.AddBuffer(TAG_BoidsAcceleration, TBaseStructure<FVector>::Get(), sizeof(FVector), CountPerStore)
				|| !Store.AddBuffer(TAG_BoidsSize, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), CountPerStore)
				|| !Store.AddBuffer(TAG_BoidsCell, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), CountPerStore))
			{
				return false;
			}
			Store.SetTotalEntityCount(CountPerStore);
			Store.SetActiveEntityCount(CountPerStore);
		}
		auto* Config = FindFProperty<FStructProperty>(FFluxPrimeBoidsSystem::StaticStruct(), TEXT("DataTagConfig"))
			->ContainerPtrToValuePtr<FBoidsSystemDataTagConfig>(&System);
		Config->EntityDataLocationConfig.EntityDataTag = TAG_BoidsLocation;
		Config->EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		Config->EntityDataAccelerationConfig.EntityDataTag = TAG_BoidsAcceleration;
		Config->EntityDataAccelerationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		Config->EntityDataSizeConfig.EntityDataTag = TAG_BoidsSize;
		Config->EntityDataSizeConfig.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();
		FindFProperty<FFloatProperty>(FFluxPrimeBoidsSystem::StaticStruct(), TEXT("SeparationWeight"))
			->SetPropertyValue_InContainer(&System, Weight);
		auto* Grid = FindFProperty<FStructProperty>(FFluxPrimeBoidsSystem::StaticStruct(), TEXT("SpatialGridSystem"))
			->ContainerPtrToValuePtr<FFluxPrimeSpatialGridSystem>(&System);
		auto* GridConfig = FindFProperty<FStructProperty>(FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("DataTagConfig"))
			->ContainerPtrToValuePtr<FSpatialGridSystemDataTagConfig>(Grid);
		GridConfig->EntityDataLocationConfig.EntityDataTag = TAG_BoidsLocation;
		GridConfig->EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		GridConfig->EntityDataCellIdConfig.EntityDataTag = TAG_BoidsCell;
		GridConfig->EntityDataCellIdConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();
		System.Initialized(Stores);
		return System.IsAllDataValid;
	}

	template <typename T>
	T* Buffer(int32 Store, FGameplayTag Tag)
	{
		return reinterpret_cast<T*>(Stores[Store].GetRawBufferData(Stores[Store].GetDataID(Tag)));
	}

	void ResetAcceleration()
	{
		for (int32 S = 0; S < Stores.Num(); ++S)
		{
			for (int32 I = 0; I < Stores[S].GetTotalEntityCount(); ++I)
			{
				Buffer<FVector>(S, TAG_BoidsAcceleration)[I] = FVector(3.0, -7.0, 11.0);
			}
		}
	}

	TArray<TArray<FVector>> CaptureAcceleration()
	{
		TArray<TArray<FVector>> Snapshot;
		for (int32 S = 0; S < Stores.Num(); ++S)
		{
			auto& Values = Snapshot.AddDefaulted_GetRef();
			Values.Append(Buffer<FVector>(S, TAG_BoidsAcceleration), Stores[S].GetTotalEntityCount());
		}
		return Snapshot;
	}
};

struct FReferenceMember
{
	int32 Store;
	int32 Row;
	int32 X;
	int32 Y;
	FVector Position;
	float Diameter;
	float RadiusSquared;
};

// Brute-force 3x3 gather oracle independent of the production spatial grid.
// Uses exact double position subtraction and reproduces the deterministic traversal order
// for both unbounded (MaxNeighbors == 0) and own-cell-first capped (MaxNeighbors > 0) modes.
TArray<TArray<FVector>> ReferenceGather(FBoidsFixture& Fixture, float Weight, int32 MaxNeighbors = 0)
{
	TArray<TArray<FVector>> Result;
	TArray<FReferenceMember> Members;
	for (int32 S = 0; S < Fixture.Stores.Num(); ++S)
	{
		auto& Values = Result.AddDefaulted_GetRef();
		Values.Append(Fixture.Buffer<FVector>(S, TAG_BoidsAcceleration), Fixture.Stores[S].GetTotalEntityCount());
		for (int32 I = 0; I < Fixture.Stores[S].GetActiveEntityCount(); ++I)
		{
			const FVector P = Fixture.Buffer<FVector>(S, TAG_BoidsLocation)[I];
			const float D = Fixture.Buffer<FFluxPrimeWrapperInt16>(S, TAG_BoidsSize)[I].ValueInt16 * 1.2f;
			const float R2 = D > KINDA_SMALL_NUMBER ? FMath::Max(1.0f, D * D) : 0.0f;
			Members.Add({
				S,
				I,
				static_cast<int32>(FMath::Clamp(FMath::FloorToInt((P.X + 10000.0) / 100.0), 0, 199)),
				static_cast<int32>(FMath::Clamp(FMath::FloorToInt((P.Y + 10000.0) / 100.0), 0, 199)),
				P,
				D,
				R2
			});
		}
	}

	if (Weight == 0.0f)
	{
		return Result;
	}

	for (int32 A = 0; A < Members.Num(); ++A)
	{
		const auto& Self = Members[A];
		if (Self.Diameter <= KINDA_SMALL_NUMBER)
		{
			continue;
		}

		TArray<int32> Candidates;
		for (int32 B = 0; B < Members.Num(); ++B)
		{
			if (B == A)
			{
				continue;
			}
			const int32 DX = Members[B].X - Self.X;
			const int32 DY = Members[B].Y - Self.Y;
			if (FMath::Abs(DX) <= 1 && FMath::Abs(DY) <= 1)
			{
				Candidates.Add(B);
			}
		}

		auto CellPriority = [&](int32 MemberIdx) -> int32
		{
			const int32 DX = Members[MemberIdx].X - Self.X;
			const int32 DY = Members[MemberIdx].Y - Self.Y;
			if (MaxNeighbors <= 0)
			{
				return Members[MemberIdx].Y * 200 + Members[MemberIdx].X;
			}
			// Bounded mode prioritizes own cell, then left/right on dy=0, then dy=-1, then dy=+1.
			if (DY == 0 && DX == 0) return 0;
			if (DY == 0 && DX < 0) return 1;
			if (DY == 0 && DX > 0) return 2;
			if (DY < 0) return 3 * 200 + Members[MemberIdx].X;
			return 4 * 200 + Members[MemberIdx].X;
		};

		Candidates.Sort([&](int32 AIndex, int32 BIndex)
		{
			const int32 PA = CellPriority(AIndex);
			const int32 PB = CellPriority(BIndex);
			return PA == PB ? AIndex < BIndex : PA < PB;
		});

		FVector Force = FVector::ZeroVector;
		int32 AppliedNeighbors = 0;
		for (int32 B : Candidates)
		{
			const auto& Other = Members[B];
			const float DX = static_cast<float>(Self.Position.X - Other.Position.X);
			const float DY = static_cast<float>(Self.Position.Y - Other.Position.Y);
			const float D2 = DX * DX + DY * DY;
			if (!(D2 > 0.1f && D2 < Self.RadiusSquared))
			{
				continue;
			}
			const float Distance = FMath::Sqrt(D2);
			const float Scale = (1.0f - Distance / Self.Diameter) / Distance;
			Force.X += DX * Scale;
			Force.Y += DY * Scale;
			if (MaxNeighbors > 0 && ++AppliedNeighbors >= MaxNeighbors)
			{
				break;
			}
		}

		Result[Self.Store][Self.Row].X += Force.X * Weight;
		Result[Self.Store][Self.Row].Y += Force.Y * Weight;
	}
	return Result;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeBoidsParityTest, "FluxPrime.Critical.BoidsParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeBoidsParityTest::RunTest(const FString& Parameters)
{
	IConsoleVariable* ParallelCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Flux.Boids.ParallelGather"));
	IConsoleVariable* MaxNeighborsCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Flux.Boids.MaxNeighbors"));
	const int32 SavedParallelCVar = ParallelCVar ? ParallelCVar->GetInt() : -1;
	const int32 SavedMaxNeighborsCVar = MaxNeighborsCVar ? MaxNeighborsCVar->GetInt() : -1;
	ON_SCOPE_EXIT
	{
		if (ParallelCVar) ParallelCVar->Set(SavedParallelCVar);
		if (MaxNeighborsCVar) MaxNeighborsCVar->Set(SavedMaxNeighborsCVar);
	};
	if (ParallelCVar) ParallelCVar->Set(-1);
	if (MaxNeighborsCVar) MaxNeighborsCVar->Set(-1);

	for (int32 Scenario = 0; Scenario < 6; ++Scenario)
	{
		FBoidsFixture Fixture;
		const float Weight = Scenario == 5 ? 0.0f : 2.0f;
		if (!TestTrue(TEXT("Fixture initializes"), Fixture.Initialize(64, Weight))) return false;
		for (int32 S = 0; S < 2; ++S)
		{
			for (int32 I = 0; I < 64; ++I)
			{
				const int32 N = S * 64 + I;
				FVector P((N % 16) * 5.0 + 0.1234567, (N / 16) * 6.0 + 0.9876543, N * 10.0);
				if (Scenario == 1) P = FVector((N % 16) * 75.0 - 600.0, (N / 16) * 75.0 - 300.0, 0.0);
				if (Scenario == 2) P += FVector(N % 2 ? 10000.0 : -10050.0, N % 3 ? 10000.0 : -10050.0, 0.0);
				if (Scenario == 3) P = FVector(10000000.1234567 + N * 0.3, 10000000.9876543 + (N % 4) * 0.31, 0.0);
				if (N % 11 == 0 && Scenario != 3) P = FVector::ZeroVector;
				Fixture.Buffer<FVector>(S, TAG_BoidsLocation)[I] = P;
				Fixture.Buffer<FFluxPrimeWrapperInt16>(S, TAG_BoidsSize)[I].ValueInt16 = 8 + N % 75;
			}
		}

		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			if (Pass == 1)
			{
				Fixture.Stores[0].SetActiveEntityCount(9);
				Fixture.Stores[1].SetActiveEntityCount(17);
				Fixture.Buffer<FVector>(0, TAG_BoidsLocation)[0] = FVector(-9999.9, 9999.8, 40.0);
			}
			if (Pass == 2)
			{
				Fixture.Stores[0].SetActiveEntityCount(0);
				Fixture.Stores[1].SetActiveEntityCount(0);
			}

			Fixture.ResetAcceleration();
			const auto Expected = ReferenceGather(Fixture, Weight);

			Fixture.System.bUseParallelNeighborScan = false;
			Fixture.System.ExecuteSystem(1.0f / 60.0f, Fixture.Stores);
			const auto SerialActual = Fixture.CaptureAcceleration();

			Fixture.ResetAcceleration();
			Fixture.System.bUseParallelNeighborScan = true;
			Fixture.System.ExecuteSystem(1.0f / 60.0f, Fixture.Stores);
			const auto ParallelActual = Fixture.CaptureAcceleration();

			for (int32 S = 0; S < 2; ++S)
			{
				for (int32 I = 0; I < 64; ++I)
				{
					const FVector& Serial = SerialActual[S][I];
					const FVector& Parallel = ParallelActual[S][I];
					if (!TestFalse(TEXT("No NaNs in parallel output"), Parallel.ContainsNaN())) return false;
					if (!TestTrue(FString::Printf(TEXT("Scenario %d pass %d store %d row %d parallel vs oracle: %s vs %s"),
						Scenario, Pass, S, I, *Parallel.ToString(), *Expected[S][I].ToString()), Parallel.Equals(Expected[S][I], 1e-4))) return false;
					if (!TestTrue(FString::Printf(TEXT("Scenario %d pass %d store %d row %d parallel vs serial exact: %s vs %s"),
						Scenario, Pass, S, I, *Parallel.ToString(), *Serial.ToString()), Parallel == Serial)) return false;
					TestEqual(TEXT("Z is unchanged"), Parallel.Z, 11.0);
				}
			}
		}
	}

	FBoidsFixture Pair;
	if (!TestTrue(TEXT("Pair initializes"), Pair.Initialize(1))) return false;
	Pair.Buffer<FVector>(0, TAG_BoidsLocation)[0] = FVector(0, 0, 50);
	Pair.Buffer<FVector>(1, TAG_BoidsLocation)[0] = FVector(30, 0, -50);
	Pair.Buffer<FFluxPrimeWrapperInt16>(0, TAG_BoidsSize)[0].ValueInt16 = 50;
	Pair.Buffer<FFluxPrimeWrapperInt16>(1, TAG_BoidsSize)[0].ValueInt16 = 25;
	Pair.ResetAcceleration();
	Pair.System.ExecuteSystem(1.0f / 60.0f, Pair.Stores);
	TestTrue(TEXT("Radius 60 pushes by -1 at distance 30"), Pair.Buffer<FVector>(0, TAG_BoidsAcceleration)[0].Equals(FVector(2, -7, 11), 1e-6));
	TestTrue(TEXT("Radius 30 excludes the exact boundary"), Pair.Buffer<FVector>(1, TAG_BoidsAcceleration)[0].Equals(FVector(3, -7, 11), 1e-6));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeBoidsParallelAndCapTest, "FluxPrime.High.BoidsParallelAndCap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeBoidsParallelAndCapTest::RunTest(const FString& Parameters)
{
	IConsoleVariable* ParallelCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Flux.Boids.ParallelGather"));
	IConsoleVariable* MaxNeighborsCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Flux.Boids.MaxNeighbors"));
	if (!TestNotNull(TEXT("Flux.Boids.ParallelGather CVar is registered"), ParallelCVar)) return false;
	if (!TestNotNull(TEXT("Flux.Boids.MaxNeighbors CVar is registered"), MaxNeighborsCVar)) return false;

	const int32 SavedParallelCVar = ParallelCVar->GetInt();
	const int32 SavedMaxNeighborsCVar = MaxNeighborsCVar->GetInt();
	ON_SCOPE_EXIT
	{
		ParallelCVar->Set(SavedParallelCVar);
		MaxNeighborsCVar->Set(SavedMaxNeighborsCVar);
	};
	ParallelCVar->Set(-1);
	MaxNeighborsCVar->Set(-1);

	// 1. Seeded crowd parity: serial vs parallel must be bit-for-bit identical and match oracle.
	{
		FBoidsFixture Seeded;
		if (!TestTrue(TEXT("Seeded fixture initializes"), Seeded.Initialize(256, 2.5f))) return false;
		TestTrue(TEXT("Default bUseParallelNeighborScan is true"), Seeded.System.bUseParallelNeighborScan);
		TestEqual(TEXT("Default MaxNeighborsPerEntity is 0 (unbounded)"), Seeded.System.MaxNeighborsPerEntity, 0);

		FRandomStream Rng(0x5150C5);
		for (int32 S = 0; S < 2; ++S)
		{
			for (int32 I = 0; I < 256; ++I)
			{
				const double X = Rng.FRandRange(-250.0f, 250.0f);
				const double Y = Rng.FRandRange(-250.0f, 250.0f);
				Seeded.Buffer<FVector>(S, TAG_BoidsLocation)[I] = FVector(X, Y, 42.0);
				Seeded.Buffer<FFluxPrimeWrapperInt16>(S, TAG_BoidsSize)[I].ValueInt16 = static_cast<int16>(20 + Rng.RandRange(0, 50));
			}
		}

		Seeded.ResetAcceleration();
		const auto Expected = ReferenceGather(Seeded, 2.5f, 0);

		Seeded.System.bUseParallelNeighborScan = false;
		Seeded.System.ExecuteSystem(1.0f / 60.0f, Seeded.Stores);
		const auto SerialOutput = Seeded.CaptureAcceleration();

		Seeded.ResetAcceleration();
		Seeded.System.bUseParallelNeighborScan = true;
		Seeded.System.ExecuteSystem(1.0f / 60.0f, Seeded.Stores);
		const auto ParallelOutput = Seeded.CaptureAcceleration();

		for (int32 S = 0; S < 2; ++S)
		{
			for (int32 I = 0; I < 256; ++I)
			{
				const FVector& Serial = SerialOutput[S][I];
				const FVector& Parallel = ParallelOutput[S][I];
				if (!TestFalse(TEXT("Seeded parallel has no NaN"), Parallel.ContainsNaN())) return false;
				if (!TestTrue(TEXT("Seeded parallel matches serial bit-for-bit"), Parallel == Serial)) return false;
				if (!TestTrue(TEXT("Seeded parallel matches 3x3 oracle"), Parallel.Equals(Expected[S][I], 1e-4))) return false;
				TestEqual(TEXT("Seeded Z unchanged"), Parallel.Z, 11.0);
			}
		}

		// 2. CVar override precedence checks.
		Seeded.System.bUseParallelNeighborScan = true;
		ParallelCVar->Set(0);
		TestFalse(TEXT("Flux.Boids.ParallelGather=0 forces serial"), Seeded.System.ResolveUseParallelNeighborScan());
		Seeded.System.bUseParallelNeighborScan = false;
		ParallelCVar->Set(1);
		TestTrue(TEXT("Flux.Boids.ParallelGather=1 forces parallel"), Seeded.System.ResolveUseParallelNeighborScan());
		ParallelCVar->Set(-1);
		TestFalse(TEXT("Flux.Boids.ParallelGather=-1 defers to property"), Seeded.System.ResolveUseParallelNeighborScan());
		Seeded.System.bUseParallelNeighborScan = true;

		// 3. Deterministic MaxNeighborsPerEntity cap across serial, parallel, and CVar override.
		for (const int32 Cap : { 1, 4, 16 })
		{
			Seeded.System.MaxNeighborsPerEntity = Cap;
			Seeded.ResetAcceleration();
			const auto ExpectedCap = ReferenceGather(Seeded, 2.5f, Cap);

			Seeded.System.bUseParallelNeighborScan = false;
			Seeded.System.ExecuteSystem(1.0f / 60.0f, Seeded.Stores);
			const auto SerialCap = Seeded.CaptureAcceleration();

			Seeded.ResetAcceleration();
			Seeded.System.bUseParallelNeighborScan = true;
			Seeded.System.ExecuteSystem(1.0f / 60.0f, Seeded.Stores);
			const auto ParallelCap = Seeded.CaptureAcceleration();

			for (int32 S = 0; S < 2; ++S)
			{
				for (int32 I = 0; I < 256; ++I)
				{
					if (!TestFalse(TEXT("Capped parallel has no NaN"), ParallelCap[S][I].ContainsNaN())) return false;
					if (!TestTrue(FString::Printf(TEXT("Cap=%d parallel == serial exact"), Cap), ParallelCap[S][I] == SerialCap[S][I])) return false;
					if (!TestTrue(FString::Printf(TEXT("Cap=%d parallel matches capped oracle"), Cap), ParallelCap[S][I].Equals(ExpectedCap[S][I], 1e-4))) return false;
				}
			}
		}

		// CVar override for MaxNeighbors.
		Seeded.System.MaxNeighborsPerEntity = 0;
		MaxNeighborsCVar->Set(4);
		TestEqual(TEXT("Flux.Boids.MaxNeighbors overrides property"), Seeded.System.ResolveMaxNeighborsPerEntity(), 4);
		Seeded.ResetAcceleration();
		const auto ExpectedCVarCap = ReferenceGather(Seeded, 2.5f, 4);
		Seeded.System.ExecuteSystem(1.0f / 60.0f, Seeded.Stores);
		const auto ActualCVarCap = Seeded.CaptureAcceleration();
		for (int32 S = 0; S < 2; ++S)
		{
			for (int32 I = 0; I < 256; ++I)
			{
				if (!TestTrue(TEXT("CVar cap=4 matches capped oracle"), ActualCVarCap[S][I].Equals(ExpectedCVarCap[S][I], 1e-4))) return false;
			}
		}
		MaxNeighborsCVar->Set(-1);
		TestEqual(TEXT("Flux.Boids.MaxNeighbors=-1 defers to property"), Seeded.System.ResolveMaxNeighborsPerEntity(), 0);
	}

	// 4. Own-cell priority under MaxNeighborsPerEntity: overlapping same-cell neighbor beats dy=-1 row.
	{
		FBoidsFixture Priority;
		if (!TestTrue(TEXT("Priority fixture initializes"), Priority.Initialize(2, 2.0f))) return false;
		// Store 0 row 0: target agent in cell (100, 100) near bottom edge y = 5.
		// Store 0 row 1: same-cell neighbor in cell (100, 100) at (10, 5) -> pushes -X.
		// Store 1 row 0 & 1: dy=-1 neighbors in cell (100, 99) at (0, -5) and (2, -5) -> push +Y.
		Priority.Buffer<FVector>(0, TAG_BoidsLocation)[0] = FVector(0.0, 5.0, 0.0);
		Priority.Buffer<FVector>(0, TAG_BoidsLocation)[1] = FVector(10.0, 5.0, 0.0);
		Priority.Buffer<FVector>(1, TAG_BoidsLocation)[0] = FVector(0.0, -5.0, 0.0);
		Priority.Buffer<FVector>(1, TAG_BoidsLocation)[1] = FVector(2.0, -5.0, 0.0);
		for (int32 S = 0; S < 2; ++S)
		{
			for (int32 I = 0; I < 2; ++I)
			{
				Priority.Buffer<FFluxPrimeWrapperInt16>(S, TAG_BoidsSize)[I].ValueInt16 = 50; // diameter = 60
			}
		}

		Priority.ResetAcceleration();
		Priority.System.MaxNeighborsPerEntity = 1;
		Priority.System.ExecuteSystem(1.0f / 60.0f, Priority.Stores);

		// With cap=1, own-cell neighbor at (10, 5) must be picked first, producing pure -X delta and 0 Y delta.
		const FVector Delta = Priority.Buffer<FVector>(0, TAG_BoidsAcceleration)[0] - FVector(3.0, -7.0, 11.0);
		TestTrue(TEXT("Cap=1 prioritizes own-cell neighbor (-X)"), Delta.X < -0.1);
		TestTrue(TEXT("Cap=1 stops before dy=-1 neighbor (Y delta == 0)"), FMath::IsNearlyZero(Delta.Y, 1e-6));
	}

	// 5. Numerical safety: zero/negative size and NaN neighbor never produce NaN/Inf acceleration.
	{
		FBoidsFixture Safety;
		if (!TestTrue(TEXT("Safety fixture initializes"), Safety.Initialize(2, 2.0f))) return false;
		const double QuietNaN = std::numeric_limits<double>::quiet_NaN();

		// Place healthy entities in cell (0, 0) so they share the exact same cell as the clamped NaN
		// neighbor and exercise the inner-loop NaN filter directly.
		// Store 0 row 0: size 0 (diameter 0) very close to Store 0 row 1 (distSq = 0.5 < 1.0).
		// Store 1 row 0: negative size (-10).
		// Store 1 row 1: corrupted NaN position (clamped into cell (0, 0)).
		Safety.Buffer<FVector>(0, TAG_BoidsLocation)[0] = FVector(-9990.0, -9990.0, 0.0);
		Safety.Buffer<FVector>(0, TAG_BoidsLocation)[1] = FVector(-9989.5, -9989.5, 0.0);
		Safety.Buffer<FVector>(1, TAG_BoidsLocation)[0] = FVector(-9989.0, -9990.0, 0.0);
		Safety.Buffer<FVector>(1, TAG_BoidsLocation)[1] = FVector(QuietNaN, QuietNaN, 0.0);
		Safety.Buffer<FFluxPrimeWrapperInt16>(0, TAG_BoidsSize)[0].ValueInt16 = 0;
		Safety.Buffer<FFluxPrimeWrapperInt16>(0, TAG_BoidsSize)[1].ValueInt16 = 40;
		Safety.Buffer<FFluxPrimeWrapperInt16>(1, TAG_BoidsSize)[0].ValueInt16 = -10;
		Safety.Buffer<FFluxPrimeWrapperInt16>(1, TAG_BoidsSize)[1].ValueInt16 = 40;

		Safety.ResetAcceleration();
		Safety.System.ExecuteSystem(1.0f / 60.0f, Safety.Stores);

		for (int32 S = 0; S < 2; ++S)
		{
			for (int32 I = 0; I < 2; ++I)
			{
				const FVector Accel = Safety.Buffer<FVector>(S, TAG_BoidsAcceleration)[I];
				TestFalse(FString::Printf(TEXT("Safety store %d row %d has no NaN"), S, I), Accel.ContainsNaN());
				TestTrue(FString::Printf(TEXT("Safety store %d row %d is finite"), S, I),
					FMath::IsFinite(Accel.X) && FMath::IsFinite(Accel.Y) && FMath::IsFinite(Accel.Z));
			}
		}
		TestTrue(TEXT("Zero-size entity receives zero force"), Safety.Buffer<FVector>(0, TAG_BoidsAcceleration)[0].Equals(FVector(3.0, -7.0, 11.0), 1e-6));
		TestTrue(TEXT("Negative-size entity receives zero force"), Safety.Buffer<FVector>(1, TAG_BoidsAcceleration)[0].Equals(FVector(3.0, -7.0, 11.0), 1e-6));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeBoidsPerformanceTest, "FluxPrime.Performance.Boids",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeBoidsPerformanceTest::RunTest(const FString& Parameters)
{
	for (int32 Dense = 0; Dense < 2; ++Dense)
	{
		FBoidsFixture Fixture;
		if (!TestTrue(TEXT("Benchmark initializes"), Fixture.Initialize(500))) return false;
		for (int32 S = 0; S < 2; ++S)
		{
			for (int32 I = 0; I < 500; ++I)
			{
				const int32 N = S * 500 + I;
				const double Spacing = Dense ? 2.5 : 25.0;
				Fixture.Buffer<FVector>(S, TAG_BoidsLocation)[I] = FVector((N % 32) * Spacing + 0.125, (N / 32) * Spacing + 0.375, 0);
				Fixture.Buffer<FFluxPrimeWrapperInt16>(S, TAG_BoidsSize)[I].ValueInt16 = 30 + N % 31;
			}
		}
		TArray<double> Samples;
		for (int32 Iteration = -100; Iteration < 1000; ++Iteration)
		{
			Fixture.ResetAcceleration();
			const double Start = FPlatformTime::Seconds();
			Fixture.System.ExecuteSystem(1.0f / 60.0f, Fixture.Stores);
			const double Milliseconds = (FPlatformTime::Seconds() - Start) * 1000.0;
			if (Iteration >= 0) Samples.Add(Milliseconds);
		}
		double Sum = 0;
		for (double Sample : Samples) Sum += Sample;
		Samples.Sort();
		AddInfo(FString::Printf(TEXT("BoidsBenchmark %s N=%d mean=%.6f p95=%.6f max=%.6f ms"),
			Dense ? TEXT("dense") : TEXT("distributed"), Samples.Num(), Sum / Samples.Num(), Samples[949], Samples.Last()));
	}
	return true;
}
#endif
