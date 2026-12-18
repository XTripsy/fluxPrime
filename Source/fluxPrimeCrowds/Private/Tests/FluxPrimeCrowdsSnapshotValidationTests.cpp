#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/DemoNetConnection.h"
#include "Engine/NetDriver.h"
#include "FluxPrimeCrowdsController.h"
#include "Managers/FluxPrimeCrowdsManager.h"
#include "Systems/FluxPrimeCrowdsSnapshotSystem.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationId, "FluxPrime.Tests.SnapshotValidation.Id");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationCell, "FluxPrime.Tests.SnapshotValidation.Cell");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationState, "FluxPrime.Tests.SnapshotValidation.State");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationLocation, "FluxPrime.Tests.SnapshotValidation.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationWaypoint, "FluxPrime.Tests.SnapshotValidation.Waypoint");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationTarget, "FluxPrime.Tests.SnapshotValidation.Target");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationAlive, "FluxPrime.Tests.SnapshotValidation.Alive");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationRotation, "FluxPrime.Tests.SnapshotValidation.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationSampleTime, "FluxPrime.Tests.SnapshotValidation.SampleTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationTargetRotation, "FluxPrime.Tests.SnapshotValidation.TargetRotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationPrevLocation, "FluxPrime.Tests.SnapshotValidation.PrevLocation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationPrevRotation, "FluxPrime.Tests.SnapshotValidation.PrevRotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationInterval, "FluxPrime.Tests.SnapshotValidation.Interval");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationArrivalTime, "FluxPrime.Tests.SnapshotValidation.ArrivalTime");

namespace
{
struct FSnapshotValidationSystem : FFluxPrimeCrowdsSnapshotSystem
{
	using FFluxPrimeCrowdsSnapshotSystem::FlushBatch;
	using FFluxPrimeCrowdsSnapshotSystem::GetRowStride;
	using FFluxPrimeCrowdsSnapshotSystem::OnSnapshotTick;
	using FFluxPrimeCrowdsSnapshotSystem::WriteRow;
};

struct FSnapshotValidationFixture
{
	UWorld* World = nullptr;
	bool bOwnsWorld = true;
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	FSnapshotValidationSystem System;
	FOnFluxPrimePayload Outbound;
	TArray<FFluxPrimeCrowdsSnapshotDataPayload> Sent;
	int32 NextSequence = 0;

	template<typename T>
	T& Property(UScriptStruct* Type, void* Object, const TCHAR* Name)
	{
		return *FindFProperty<FStructProperty>(Type, Name)->ContainerPtrToValuePtr<T>(Object);
	}

	void AddBuffer(FFluxPrimeArchetypeDataStore& Store, FGameplayTag Tag, UScriptStruct* Type)
	{
		Store.AddBuffer(Tag, Type, Type->GetStructureSize(), 4);
	}

	explicit FSnapshotValidationFixture(const bool bHasAuthority = false, const bool bBindOutbound = true,
		UWorld* ExternalWorld = nullptr, FOnFluxPrimePayload* ExternalOutbound = nullptr)
	{
		if (ExternalWorld)
		{
			World = ExternalWorld;
			bOwnsWorld = false;
		}
		else
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			bOwnsWorld = true;
		}

		if (bBindOutbound && !ExternalOutbound)
		{
			Outbound.BindLambda([this](const FInstancedStruct& Payload)
			{
				if (const FFluxPrimeCrowdsSnapshotDataPayload* Data =
					Payload.GetPtr<FFluxPrimeCrowdsSnapshotDataPayload>())
				{
					Sent.Add(*Data);
				}
			});
		}

		Stores.SetNum(2);

		for (FFluxPrimeArchetypeDataStore& Store : Stores)
		{
			Store.SetTotalEntityCount(4);
			Store.SetActiveEntityCount(4);
			AddBuffer(Store, TAG_SnapshotValidationId, FFluxPrimeWrapperInt16::StaticStruct());
			AddBuffer(Store, TAG_SnapshotValidationCell, FFluxPrimeWrapperInt32::StaticStruct());
			AddBuffer(Store, TAG_SnapshotValidationState, FFluxPrimeWrapperInt8::StaticStruct());
			AddBuffer(Store, TAG_SnapshotValidationLocation, TBaseStructure<FVector>::Get());
			AddBuffer(Store, TAG_SnapshotValidationWaypoint, TBaseStructure<FVector>::Get());
			AddBuffer(Store, TAG_SnapshotValidationTarget, TBaseStructure<FVector>::Get());
			AddBuffer(Store, TAG_SnapshotValidationAlive, FFluxPrimeWrapperBool::StaticStruct());
			AddBuffer(Store, TAG_SnapshotValidationRotation, TBaseStructure<FRotator>::Get());
			AddBuffer(Store, TAG_SnapshotValidationSampleTime, FFluxPrimeWrapperFloat::StaticStruct());
			AddBuffer(Store, TAG_SnapshotValidationTargetRotation, TBaseStructure<FRotator>::Get());
			AddBuffer(Store, TAG_SnapshotValidationPrevLocation, TBaseStructure<FVector>::Get());
			AddBuffer(Store, TAG_SnapshotValidationPrevRotation, TBaseStructure<FRotator>::Get());
			AddBuffer(Store, TAG_SnapshotValidationInterval, FFluxPrimeWrapperFloat::StaticStruct());
			AddBuffer(Store, TAG_SnapshotValidationArrivalTime, FFluxPrimeWrapperFloat::StaticStruct());
		}

		auto& Config = Property<FSnapshotSystemDataTagConfig>(System.StaticStruct(), &System, TEXT("DataTagConfig"));
		Config.EntityDataIdConfig = { TAG_SnapshotValidationId, FFluxPrimeWrapperInt16::StaticStruct() };
		Config.EntityDataCellIdConfig = { TAG_SnapshotValidationCell, FFluxPrimeWrapperInt32::StaticStruct() };
		Config.EntityDataStateConfig = { TAG_SnapshotValidationState, FFluxPrimeWrapperInt8::StaticStruct() };
		Config.EntityDataLocationConfig = { TAG_SnapshotValidationLocation, TBaseStructure<FVector>::Get() };
		Config.EntityDataCurrentWaypointLocationConfig = { TAG_SnapshotValidationWaypoint, TBaseStructure<FVector>::Get() };
		Config.EntityDataTargetLocationConfig = { TAG_SnapshotValidationTarget, TBaseStructure<FVector>::Get() };
		Config.EntityDataConditionAliveConfig = { TAG_SnapshotValidationAlive, FFluxPrimeWrapperBool::StaticStruct() };
		Config.EntityDataRotationConfig = { TAG_SnapshotValidationRotation, TBaseStructure<FRotator>::Get() };
		Config.EntityDataSnapshotSampleTimeConfig = { TAG_SnapshotValidationSampleTime, FFluxPrimeWrapperFloat::StaticStruct() };
		Config.EntityDataSnapshotTargetRotationConfig = { TAG_SnapshotValidationTargetRotation, TBaseStructure<FRotator>::Get() };
		Config.EntityDataSnapshotPrevLocationConfig = { TAG_SnapshotValidationPrevLocation, TBaseStructure<FVector>::Get() };
		Config.EntityDataSnapshotPrevRotationConfig = { TAG_SnapshotValidationPrevRotation, TBaseStructure<FRotator>::Get() };
		Config.EntityDataSnapshotIntervalConfig = { TAG_SnapshotValidationInterval, FFluxPrimeWrapperFloat::StaticStruct() };
		Config.EntityDataSnapshotConsumedTimeConfig = { TAG_SnapshotValidationArrivalTime, FFluxPrimeWrapperFloat::StaticStruct() };

		auto& Grid = Property<FFluxPrimeSpatialGridSystem>(System.StaticStruct(), &System, TEXT("SpatialGridSystems"));
		auto& GridConfig = Property<FSpatialGridSystemDataTagConfig>(Grid.StaticStruct(), &Grid, TEXT("DataTagConfig"));
		GridConfig.EntityDataLocationConfig.EntityDataTag = TAG_SnapshotValidationLocation;
		GridConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		GridConfig.EntityDataCellIdConfig.EntityDataTag = TAG_SnapshotValidationCell;
		GridConfig.EntityDataCellIdConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();

		FFluxPrimeSnapshotSystemContext Context;
		Context.world = World;
		Context.onOutboundPayload = ExternalOutbound ? ExternalOutbound : &Outbound;
		Context.dataStores = &Stores;
		Context.hasAuthority = bHasAuthority;
		System.Initialized(Context);

		for (int32 Type = 0; Type < Stores.Num(); ++Type)
		{
			for (int32 Row = 0; Row < 4; ++Row)
			{
				Waypoint(Type, Row) = FVector(1000 * Type + Row, 2000, 3000);
				State(Type, Row).ValueInt8 = 2;
				Alive(Type, Row).ValueBool = true;
			}
		}
	}

	~FSnapshotValidationFixture()
	{
		if (bOwnsWorld && World)
		{
			World->DestroyWorld(false);
		}
	}

	FFluxPrimeWrapperInt32& CellId(int32 Type, int32 Row)
	{
		return reinterpret_cast<FFluxPrimeWrapperInt32*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationCell)))[Row];
	}

	FVector& Waypoint(int32 Type, int32 Row)
	{
		return reinterpret_cast<FVector*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationWaypoint)))[Row];
	}

	FVector& Location(int32 Type, int32 Row)
	{
		return reinterpret_cast<FVector*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationLocation)))[Row];
	}

	FVector& Target(int32 Type, int32 Row)
	{
		return reinterpret_cast<FVector*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationTarget)))[Row];
	}

	FFluxPrimeWrapperInt8& State(int32 Type, int32 Row)
	{
		return reinterpret_cast<FFluxPrimeWrapperInt8*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationState)))[Row];
	}

	FFluxPrimeWrapperBool& Alive(int32 Type, int32 Row)
	{
		return reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationAlive)))[Row];
	}

	FFluxPrimeWrapperFloat& SampleTime(int32 Type, int32 Row)
	{
		return reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationSampleTime)))[Row];
	}

	FRotator& TargetRotation(int32 Type, int32 Row)
	{
		return reinterpret_cast<FRotator*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationTargetRotation)))[Row];
	}

	FVector& PrevLocation(int32 Type, int32 Row)
	{
		return reinterpret_cast<FVector*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationPrevLocation)))[Row];
	}

	FRotator& PrevRotation(int32 Type, int32 Row)
	{
		return reinterpret_cast<FRotator*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationPrevRotation)))[Row];
	}

	FFluxPrimeWrapperFloat& Interval(int32 Type, int32 Row)
	{
		return reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationInterval)))[Row];
	}

	TArray<int32> CurrentCounts() const
	{
		TArray<int32> Counts;
		for (const FFluxPrimeArchetypeDataStore& Store : Stores)
		{
			Counts.Add(Store.GetActiveEntityCount());
		}
		return Counts;
	}

	FInstancedStruct MakeEntry(int32 Type, int32 Row)
	{
		FFluxPrimeCrowdsSnapshotDataPayload Payload;
		Payload.Envelope.Sequence = ++NextSequence;
		Payload.Envelope.SampleTime = 12.5f;
		Payload.SnapshotActiveEntityCountDatas = CurrentCounts();

		FFluxPrimeCrowdsSnapshotData Entry;
		Entry.CrowdType = Type;
		Entry.CrowdIndex = Row;
		Entry.CrowdState = 3;
		Entry.CrowdConditionAlive = false;
		Entry.CrowdNewWaypointLocation = FVector(7, 8, 9);
		Entry.CrowdYaw = 90.0f;
		Payload.SnapshotDatas.Add(Entry);

		return FInstancedStruct::Make(Payload);
	}

	FInstancedStruct MakeEntryAtSequence(int32 Type, int32 Row, int32 Sequence, const FVector& LocationValue)
	{
		FFluxPrimeCrowdsSnapshotDataPayload Payload;
		Payload.Envelope.Sequence = Sequence;
		Payload.Envelope.SampleTime = 20.0f;
		Payload.SnapshotActiveEntityCountDatas = CurrentCounts();

		FFluxPrimeCrowdsSnapshotData Entry;
		Entry.CrowdType = Type;
		Entry.CrowdIndex = Row;
		Entry.CrowdState = 1;
		Entry.CrowdConditionAlive = true;
		Entry.CrowdNewWaypointLocation = LocationValue;
		Payload.SnapshotDatas.Add(Entry);

		return FInstancedStruct::Make(Payload);
	}

	FInstancedStruct MakeCounts(const TArray<int32>& Counts)
	{
		FFluxPrimeCrowdsSnapshotDataPayload Payload;
		Payload.Envelope.Sequence = ++NextSequence;
		Payload.Envelope.SampleTime = 12.5f;
		Payload.SnapshotActiveEntityCountDatas = Counts;
		return FInstancedStruct::Make(Payload);
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSnapshotValidationTest, "FluxPrime.High.SnapshotValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSnapshotValidationTest::RunTest(const FString& Parameters)
{
	FSnapshotValidationFixture Fixture;

	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntry(1, 3));
	TestTrue(TEXT("Valid snapshot entry still applies"), Fixture.Waypoint(1, 3).Equals(FVector(7, 8, 9)));
	TestEqual(TEXT("Valid snapshot state applies"), Fixture.State(1, 3).ValueInt8, 3);
	TestFalse(TEXT("Valid snapshot alive flag applies"), Fixture.Alive(1, 3).ValueBool);
	TestEqual(TEXT("Sample time is published to the interpolation buffer"), Fixture.SampleTime(1, 3).ValueFloat, 12.5f);
	TestEqual(TEXT("Travel yaw is published to the target rotation buffer"), static_cast<float>(Fixture.TargetRotation(1, 3).Yaw), 90.0f);
	TestEqual(TEXT("The first sample opens no interpolation window"), Fixture.Interval(1, 3).ValueFloat, 0.0f);
	TestTrue(TEXT("The spawn position is kept as the next window start"),
		Fixture.PrevLocation(1, 3).Equals(FVector(1003, 2000, 3000)));

	const FVector TypeSentinel = Fixture.Waypoint(0, 0);
	const int8 StateSentinel = Fixture.State(0, 0).ValueInt8;
	const bool AliveSentinel = Fixture.Alive(0, 0).ValueBool;

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntry(2, 0));
	TestTrue(TEXT("Out-of-range archetype is rejected"), Fixture.Waypoint(0, 0).Equals(TypeSentinel));
	TestEqual(TEXT("Out-of-range archetype leaves state"), Fixture.State(0, 0).ValueInt8, StateSentinel);
	TestEqual(TEXT("Out-of-range archetype leaves alive flag"), Fixture.Alive(0, 0).ValueBool, AliveSentinel);

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 2);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntry(0, 4));
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntry(0, -1));
	TestTrue(TEXT("Out-of-range rows are rejected"), Fixture.Waypoint(0, 0).Equals(TypeSentinel));
	TestEqual(TEXT("Out-of-range rows leave state"), Fixture.State(0, 0).ValueInt8, StateSentinel);

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeCounts({ 4, 4, 4 }));
	TestEqual(TEXT("Oversized count payload is rejected"), Fixture.Stores[0].GetActiveEntityCount(), 4);
	TestEqual(TEXT("Oversized count payload leaves later stores untouched"), Fixture.Stores[1].GetActiveEntityCount(), 4);

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeCounts({ 4, 5 }));
	TestEqual(TEXT("Count above pool is rejected before any write"), Fixture.Stores[0].GetActiveEntityCount(), 4);
	TestEqual(TEXT("Count above pool leaves later stores untouched"), Fixture.Stores[1].GetActiveEntityCount(), 4);

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeCounts({ -1, 4 }));
	TestEqual(TEXT("Negative count is rejected"), Fixture.Stores[0].GetActiveEntityCount(), 4);

	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeCounts({ 1, 4 }));
	TestEqual(TEXT("Valid count payload applies the exact prefix, not active-1"), Fixture.Stores[0].GetActiveEntityCount(), 1);
	TestEqual(TEXT("Valid count payload keeps later stores"), Fixture.Stores[1].GetActiveEntityCount(), 4);

	// The apply hands interpolation two real samples: the previous target and the server spacing.
	Fixture.System.ApplyPayload(Fixture.Stores,
		Fixture.MakeEntryAtSequence(1, 3, Fixture.System.GetLastAppliedSequence() + 1, FVector(11, 11, 11)));

	TestEqual(TEXT("Server spacing becomes the interpolation window"),
		Fixture.Interval(1, 3).ValueFloat, 7.5f);
	TestTrue(TEXT("The previous target becomes the window start"),
		Fixture.PrevLocation(1, 3).Equals(FVector(7, 8, 9)));
	TestEqual(TEXT("The previous wire yaw becomes the window start"),
		static_cast<float>(Fixture.PrevRotation(1, 3).Yaw), 90.0f);

	// Out-of-order delivery: the older payload must not overwrite newer authoritative state.
	Fixture.Stores[0].SetActiveEntityCount(4);
	const int32 SequenceBefore = Fixture.System.GetLastAppliedSequence();
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntryAtSequence(0, 1, SequenceBefore + 2, FVector(11, 11, 11)));
	TestTrue(TEXT("Newer sequence applies"), Fixture.Waypoint(0, 1).Equals(FVector(11, 11, 11)));
	const int32 DroppedBefore = Fixture.System.GetDroppedStalePayloads();
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntryAtSequence(0, 1, SequenceBefore + 1, FVector(22, 22, 22)));
	TestTrue(TEXT("Older sequence is ignored"), Fixture.Waypoint(0, 1).Equals(FVector(11, 11, 11)));
	TestEqual(TEXT("Older sequence is counted as dropped"),
		Fixture.System.GetDroppedStalePayloads(), DroppedBefore + 1);

	// The synthetic stale payload jumped the sequence forward; keep later payloads newer than it.
	Fixture.NextSequence = Fixture.System.GetLastAppliedSequence() + 1;

	// The configured pool can exceed the buffers actually allocated; trust the allocation, not the count.
	Fixture.Stores[0].SetTotalEntityCount(6);
	Fixture.Stores[0].SetActiveEntityCount(4);
	const FVector BufferSentinel = Fixture.Waypoint(0, 3);

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntry(0, 4));
	TestTrue(TEXT("Row past the allocated buffer is rejected"), Fixture.Waypoint(0, 3).Equals(BufferSentinel));

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeCounts({ 5, 4 }));
	TestEqual(TEXT("Count past the allocated buffer is rejected"), Fixture.Stores[0].GetActiveEntityCount(), 4);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSnapshotSendTest, "FluxPrime.High.SnapshotSend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSnapshotSendTest::RunTest(const FString& Parameters)
{
	FSnapshotValidationFixture Fixture(true);

	for (int32 Type = 0; Type < Fixture.Stores.Num(); ++Type)
	{
		for (int32 Row = 0; Row < 4; ++Row)
		{
			Fixture.Location(Type, Row) = FVector::ZeroVector;
			Fixture.Target(Type, Row) = FVector::ZeroVector;
		}
	}

	Fixture.System.ExecuteSystem(0.2f, Fixture.Stores);

	TestTrue(TEXT("A snapshot batch is emitted"), Fixture.Sent.Num() >= 1);
	if (Fixture.Sent.IsEmpty()) return false;

	const FFluxPrimeCrowdsSnapshotDataPayload& First = Fixture.Sent.Last();
	TestEqual(TEXT("Exact active count is sent, not active-1"), First.SnapshotActiveEntityCountDatas[0], 4);
	TestEqual(TEXT("Every active row is serialized (2 archetypes x 4 rows)"), First.SnapshotDatas.Num(), 8);
	TestTrue(TEXT("Sequence starts above zero"), First.Envelope.Sequence > 0);
	for (const FFluxPrimeCrowdsSnapshotData& Row : First.SnapshotDatas)
	{
		TestFalse(TEXT("Unbound playback stays absent"), Row.bHasPlayback);
	}

	const int32 FirstSequence = First.Envelope.Sequence;
	const int32 FirstBatchCount = Fixture.Sent.Num();

	Fixture.System.ExecuteSystem(0.2f, Fixture.Stores);

	TestTrue(TEXT("A later tick emits more batches"), Fixture.Sent.Num() > FirstBatchCount);
	if (Fixture.Sent.Num() > FirstBatchCount)
	{
		TestTrue(TEXT("Sequence is monotonic across ticks"),
			Fixture.Sent.Last().Envelope.Sequence > FirstSequence);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSnapshotPlaybackPayloadTest, "FluxPrime.High.SnapshotPlaybackPayload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSnapshotPlaybackPayloadTest::RunTest(const FString& Parameters)
{
	FSnapshotValidationFixture Server(true);
	FSnapshotValidationFixture Client;
	TestEqual(TEXT("Staging uses the entire crowd row"), Server.System.GetRowStride(),
		static_cast<int32>(sizeof(FFluxPrimeCrowdsSnapshotData)));

	Server.Location(0, 1) = FVector(7, 8, 9);
	Server.System.OnSnapshotTick(Server.Stores);
	FFluxPrimeCrowdsSnapshotData Rows[3];
	Server.System.WriteRow(reinterpret_cast<uint8*>(&Rows[0]), { 0, 0, &Server.Stores[0] });
	Server.System.WriteRow(reinterpret_cast<uint8*>(&Rows[1]), { 0, 1, &Server.Stores[0] });

	// Inject present samples only in this fixture while production sends absent samples.
	Rows[0].bHasPlayback = true;
	Rows[0].VariantOrdinal = 0;
	Rows[1].bHasPlayback = true;
	Rows[1].VariantOrdinal = 255;
	Rows[1].PhaseSeconds = 1.25f;
	Rows[1].RestartSerial = 0x80000001u;

	Rows[2] = Rows[1];
	Server.System.WriteRow(reinterpret_cast<uint8*>(&Rows[2]), { 0, 2, &Server.Stores[0] });
	FFluxPrimeSnapshotEnvelope Envelope;
	Envelope.Sequence = 1;
	Envelope.SampleTime = 12.5f;
	Server.System.FlushBatch(TConstArrayView<uint8>(reinterpret_cast<const uint8*>(Rows), sizeof(Rows)),
		UE_ARRAY_COUNT(Rows), Envelope, Server.Stores);
	if (!TestEqual(TEXT("One full batch"), Server.Sent.Num(), 1)) return false;

	const auto& Batch = Server.Sent[0].SnapshotDatas;
	if (!TestEqual(TEXT("Three complete rows"), Batch.Num(), 3)) return false;
	TestTrue(TEXT("Ordinal zero can be present"), Batch[0].bHasPlayback && Batch[0].VariantOrdinal == 0);
	TestTrue(TEXT("Ordinal 255 can be present"), Batch[1].bHasPlayback && Batch[1].VariantOrdinal == 255);
	TestEqual(TEXT("Phase survives batching"), Batch[1].PhaseSeconds, 1.25f);
	TestEqual(TEXT("Full restart serial survives batching"), Batch[1].RestartSerial, 0x80000001u);
	TestFalse(TEXT("Reused slot is absent"), Batch[2].bHasPlayback);
	TestEqual(TEXT("Reused ordinal cleared"), Batch[2].VariantOrdinal, uint8(0));
	TestEqual(TEXT("Reused phase cleared"), Batch[2].PhaseSeconds, 0.0f);
	TestEqual(TEXT("Reused serial cleared"), Batch[2].RestartSerial, 0u);
	TestTrue(TEXT("Client accepts the batch"),
		Client.System.ApplyPayload(Client.Stores, FInstancedStruct::Make(Server.Sent[0])));
	TestTrue(TEXT("Transform stays independent of playback"), Client.Waypoint(0, 1).Equals(FVector(7, 8, 9)));

	Server.System.WriteRow(reinterpret_cast<uint8*>(&Rows[1]), { INDEX_NONE, 1, nullptr });
	TestFalse(TEXT("Early return clears stale playback"), Rows[1].bHasPlayback);
	TestEqual(TEXT("Early return invalidates the address"), Rows[1].CrowdIndex, int16(INDEX_NONE));

	Server.Stores[0].SetActiveEntityCount(0);
	++Envelope.Sequence;
	Server.System.FlushBatch({}, 0, Envelope, Server.Stores);
	if (!TestEqual(TEXT("Empty batch emitted"), Server.Sent.Num(), 2)) return false;
	TestTrue(TEXT("Empty batch retains no rows"), Server.Sent[1].SnapshotDatas.IsEmpty());
	TestTrue(TEXT("Client accepts counts alone"),
		Client.System.ApplyPayload(Client.Stores, FInstancedStruct::Make(Server.Sent[1])));
	TestEqual(TEXT("Empty batch updates the active prefix"), Client.Stores[0].GetActiveEntityCount(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSnapshotZeroClientSkipTest, "FluxPrime.High.SnapshotZeroClientSkip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSnapshotZeroClientSkipTest::RunTest(const FString& Parameters)
{
	FBoolProperty* IsReplicatedProp =
		FindFProperty<FBoolProperty>(AFluxPrimeBaseController::StaticClass(), TEXT("IsReplicated"));
	if (!TestNotNull(TEXT("BaseController IsReplicated property exists"), IsReplicatedProp)) return false;

	UClass* IpNetDriverClass = StaticLoadClass(UNetDriver::StaticClass(), nullptr,
		TEXT("/Script/OnlineSubsystemUtils.IpNetDriver"));
	if (!TestNotNull(TEXT("IpNetDriver class loaded for listen-server simulation"), IpNetDriverClass)) return false;

	// (a) Standalone replicated controller leaves OutboundPayload unbound and skips all snapshot work.
	{
		UWorld* StandaloneWorld = UWorld::CreateWorld(EWorldType::Game, false);
		if (!TestNotNull(TEXT("Standalone world created"), StandaloneWorld)) return false;
		TestEqual(TEXT("Standalone world reports NM_Standalone"), StandaloneWorld->GetNetMode(), NM_Standalone);

		AFluxPrimeCrowdsController* Controller = StandaloneWorld->SpawnActorDeferred<AFluxPrimeCrowdsController>(
			AFluxPrimeCrowdsController::StaticClass(), FTransform::Identity);
		if (!TestNotNull(TEXT("Standalone crowds controller spawned"), Controller))
		{
			StandaloneWorld->DestroyWorld(false);
			return false;
		}
		IsReplicatedProp->SetPropertyValue_InContainer(Controller, true);
		Controller->FinishSpawning(FTransform::Identity);

		AddExpectedError(TEXT("ManagerConfiguration is not set"), EAutomationExpectedErrorFlags::Contains, 1);
		if (!Controller->HasActorBegunPlay())
		{
			Controller->DispatchBeginPlay();
		}

		UFluxPrimeCrowdsManager* Manager = Controller->GetCrowdsManager();
		if (TestNotNull(TEXT("Standalone crowds manager exists"), Manager))
		{
			TestFalse(TEXT("Standalone replicated controller does not bind OutboundPayload"),
				Manager->OutboundPayload.IsBound());

			FSnapshotValidationFixture StandaloneFixture(true, false, StandaloneWorld, &Manager->OutboundPayload);
			for (int32 Type = 0; Type < StandaloneFixture.Stores.Num(); ++Type)
			{
				for (int32 Row = 0; Row < 4; ++Row)
				{
					StandaloneFixture.Location(Type, Row) = FVector::ZeroVector;
					StandaloneFixture.Target(Type, Row) = FVector::ZeroVector;
					StandaloneFixture.CellId(Type, Row).ValueInt32 = -999;
				}
			}

			StandaloneFixture.System.ExecuteSystem(0.2f, StandaloneFixture.Stores);
			TestEqual(TEXT("Standalone unbound controller flushes zero payloads"),
				StandaloneFixture.System.GetFlushedPayloadCount(), 0);
			TestEqual(TEXT("Standalone unbound controller skips SpatialGrid rebuild"),
				StandaloneFixture.CellId(0, 0).ValueInt32, -999);
		}

		StandaloneWorld->DestroyWorld(false);
	}

	// Verify listen-server replicated controller still binds OutboundPayload on authority.
	{
		UWorld* ListenControllerWorld = UWorld::CreateWorld(EWorldType::Game, false);
		if (!TestNotNull(TEXT("Listen controller world created"), ListenControllerWorld)) return false;

		UNetDriver* NetDriver = NewObject<UNetDriver>(GetTransientPackage(), IpNetDriverClass);
		ListenControllerWorld->SetNetDriver(NetDriver);
		TestEqual(TEXT("Listen controller world reports NM_ListenServer"),
			ListenControllerWorld->GetNetMode(), NM_ListenServer);

		AFluxPrimeCrowdsController* Controller = ListenControllerWorld->SpawnActorDeferred<AFluxPrimeCrowdsController>(
			AFluxPrimeCrowdsController::StaticClass(), FTransform::Identity);
		if (TestNotNull(TEXT("Listen-server crowds controller spawned"), Controller))
		{
			IsReplicatedProp->SetPropertyValue_InContainer(Controller, true);
			Controller->FinishSpawning(FTransform::Identity);

			AddExpectedError(TEXT("ManagerConfiguration is not set"), EAutomationExpectedErrorFlags::Contains, 1);
			if (!Controller->HasActorBegunPlay())
			{
				Controller->DispatchBeginPlay();
			}

			UFluxPrimeCrowdsManager* Manager = Controller->GetCrowdsManager();
			if (TestNotNull(TEXT("Listen-server crowds manager exists"), Manager))
			{
				TestTrue(TEXT("Listen-server replicated controller binds OutboundPayload"),
					Manager->OutboundPayload.IsBound());
			}
		}

		ListenControllerWorld->SetNetDriver(nullptr);
		ListenControllerWorld->DestroyWorld(false);
	}

	// (c) & (d) Zero-client listen-server syncs CompactionGeneration without flushing or rebuilding the
	// spatial grid, and delivers the updated generation when a late-joining client connects.
	{
		UWorld* ServerWorld = UWorld::CreateWorld(EWorldType::Game, false);
		if (!TestNotNull(TEXT("Listen-server world created"), ServerWorld)) return false;

		UNetDriver* NetDriver = NewObject<UNetDriver>(GetTransientPackage(), IpNetDriverClass);
		ServerWorld->SetNetDriver(NetDriver);
		TestEqual(TEXT("Server world reports NM_ListenServer"), ServerWorld->GetNetMode(), NM_ListenServer);
		TestTrue(TEXT("Server starts with zero client connections"), NetDriver->ClientConnections.IsEmpty());

		FSnapshotValidationFixture ServerFixture(true, true, ServerWorld);
		for (int32 Type = 0; Type < ServerFixture.Stores.Num(); ++Type)
		{
			for (int32 Row = 0; Row < 4; ++Row)
			{
				ServerFixture.Location(Type, Row) = FVector::ZeroVector;
				ServerFixture.Target(Type, Row) = FVector::ZeroVector;
				ServerFixture.CellId(Type, Row).ValueInt32 = -999;
			}
		}

		// Zero clients, no compaction: no payloads flushed, no SpatialGrid rebuild.
		ServerFixture.System.ExecuteSystem(0.2f, ServerFixture.Stores);
		TestEqual(TEXT("Zero-client listen-server flushes zero payloads"),
			ServerFixture.System.GetFlushedPayloadCount(), 0);
		TestEqual(TEXT("Zero-client listen-server emits zero outbound messages"), ServerFixture.Sent.Num(), 0);
		TestEqual(TEXT("Zero-client listen-server keeps generation 0 without compaction"),
			ServerFixture.System.GetCompactionGeneration(), 0);
		TestEqual(TEXT("Zero-client listen-server skips SpatialGrid rebuild"),
			ServerFixture.CellId(0, 0).ValueInt32, -999);

		// Compaction via DataStore swap while zero clients are connected: generation advances without flushing.
		ServerFixture.Stores[0].SwapManualBuffer(0, 3);
		ServerFixture.Stores[0].SetActiveEntityCount(3);
		ServerFixture.System.ExecuteSystem(0.2f, ServerFixture.Stores);
		TestEqual(TEXT("Zero-client listen-server advances CompactionGeneration on store compaction"),
			ServerFixture.System.GetCompactionGeneration(), 1);
		TestEqual(TEXT("Zero-client compaction still flushes zero payloads"),
			ServerFixture.System.GetFlushedPayloadCount(), 0);
		TestEqual(TEXT("Zero-client compaction emits zero outbound messages"), ServerFixture.Sent.Num(), 0);
		TestEqual(TEXT("Zero-client compaction still skips SpatialGrid rebuild"),
			ServerFixture.CellId(0, 0).ValueInt32, -999);
		TestFalse(TEXT("Zero-client compaction clears bCompactionSyncTick on early return"),
			ServerFixture.System.IsCompactionSyncTick());

		// Explicit NotifyCompaction paired with store swap does not double-bump generation.
		ServerFixture.Stores[0].SwapManualBuffer(0, 2);
		ServerFixture.Stores[0].SetActiveEntityCount(2);
		ServerFixture.System.NotifyCompaction(0, 0, 2);
		ServerFixture.System.ExecuteSystem(0.2f, ServerFixture.Stores);
		TestEqual(TEXT("Explicit NotifyCompaction plus store swap bumps generation once"),
			ServerFixture.System.GetCompactionGeneration(), 2);
		TestEqual(TEXT("Zero-client explicit compaction still flushes zero payloads"),
			ServerFixture.System.GetFlushedPayloadCount(), 0);

		// Late-joining client connects: next tick flushes snapshots carrying the updated CompactionGeneration.
		UDemoNetConnection* ClientConn = NewObject<UDemoNetConnection>(GetTransientPackage());
		NetDriver->ClientConnections.Add(ClientConn);

		ServerFixture.System.ExecuteSystem(0.2f, ServerFixture.Stores);
		TestTrue(TEXT("Listen-server flushes payloads once a client connects"),
			ServerFixture.System.GetFlushedPayloadCount() >= 1);
		TestTrue(TEXT("Listen-server emits outbound payload once a client connects"),
			!ServerFixture.Sent.IsEmpty());
		TestNotEqual(TEXT("Listen-server runs SpatialGrid rebuild once a client connects"),
			ServerFixture.CellId(0, 0).ValueInt32, -999);

		if (!ServerFixture.Sent.IsEmpty())
		{
			TestEqual(TEXT("Late-join outbound envelope carries updated CompactionGeneration"),
				ServerFixture.Sent.Last().Envelope.CompactionGeneration, 2);

			FSnapshotValidationFixture ClientFixture(false);
			ClientFixture.SampleTime(0, 0).ValueFloat = 5.0f;
			ClientFixture.Interval(0, 0).ValueFloat = 0.033f;

			bool bObservedGenerationChange = false;
			for (const FFluxPrimeCrowdsSnapshotDataPayload& OutboundPayload : ServerFixture.Sent)
			{
				const bool bApplied = ClientFixture.System.ApplyPayload(
					ClientFixture.Stores, FInstancedStruct::Make(OutboundPayload));
				TestTrue(TEXT("Late-joining client applies flushed payload"), bApplied);
				bObservedGenerationChange |= ClientFixture.System.DidCompactionGenerationChangeOnApply();
			}

			TestTrue(TEXT("Late-joining client detects CompactionGeneration change on apply"),
				bObservedGenerationChange);
			TestEqual(TEXT("Late-joining client records server CompactionGeneration"),
				ClientFixture.System.GetLastAppliedCompactionGeneration(), 2);
			TestEqual(TEXT("Late-joining client receives compacted active entity count"),
				ClientFixture.Stores[0].GetActiveEntityCount(), 2);
		}

		NetDriver->ClientConnections.Reset();
		ServerWorld->SetNetDriver(nullptr);
		ServerWorld->DestroyWorld(false);
	}

	return true;
}
#endif
