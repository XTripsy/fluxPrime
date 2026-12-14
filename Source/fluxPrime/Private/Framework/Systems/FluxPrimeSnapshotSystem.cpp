#include "Framework/Systems/FluxPrimeSnapshotSystem.h"

#include "Engine/NetDriver.h"
#include "Engine/World.h"

void FFluxPrimeSnapshotSystem::Initialized(const FFluxPrimeSnapshotInitContext& Context)
{
	World = Context.World;
	Outbound = Context.Outbound;
	HasAuthority = Context.HasAuthority;

	IsAllDataValid = true;
	ResetSnapshotState();

	if (Context.DataStores)
	{
		ObservedStoreCompactionGenerations.SetNumUninitialized(Context.DataStores->Num());
		for (int32 Index = 0; Index < Context.DataStores->Num(); ++Index)
		{
			ObservedStoreCompactionGenerations[Index] = (*Context.DataStores)[Index].GetCompactionGeneration();
		}
	}

	RowStride = FMath::Max(GetRowStride(), 0);
	const int32 BatchLimit = FMath::Max(MaxBandwidthBuffer, 1);

	// One allocation for the lifetime of the system. SetNumUninitialized never shrinks the
	// allocation, so repeated Initialized calls reuse the same block.
	RowStaging.Reset();
	if (RowStride > 0)
	{
		RowStaging.SetNumUninitialized(BatchLimit * RowStride);
	}

	OnSnapshotInitialized(Context);
}

void FFluxPrimeSnapshotSystem::ResetSnapshotState()
{
	CurrentTime = 0.0f;
	LastSampleTime = 0.0f;
	NetworkTickCounter = 0;
	SequenceCounter = 0;
	LastAppliedSequence = 0;
	DroppedStalePayloads = 0;
	FlushedPayloadCount = 0;
	CompactionGeneration = 0;
	LastAppliedCompactionGeneration = 0;
	bPendingCompactionSync = false;
	bExplicitCompactionBumpPending = false;
	bCompactionSyncTick = false;
	bCompactionGenerationChangedOnApply = false;
	ObservedStoreCompactionGenerations.Reset();
}

void FFluxPrimeSnapshotSystem::NotifyCompaction(const int32 Archetype, const int32 RowA, const int32 RowB)
{
	++CompactionGeneration;
	bPendingCompactionSync = true;
	bExplicitCompactionBumpPending = true;
	OnSnapshotCompaction(Archetype, RowA, RowB);
}

bool FFluxPrimeSnapshotSystem::SyncStoreCompactionGenerations(
	const TArray<FFluxPrimeArchetypeDataStore>& DataStores)
{
	bool bStoreChanged = false;
	if (ObservedStoreCompactionGenerations.Num() != DataStores.Num())
	{
		ObservedStoreCompactionGenerations.SetNumZeroed(DataStores.Num());
	}

	for (int32 Index = 0; Index < DataStores.Num(); ++Index)
	{
		const uint32 StoreGeneration = DataStores[Index].GetCompactionGeneration();
		if (ObservedStoreCompactionGenerations[Index] != StoreGeneration)
		{
			ObservedStoreCompactionGenerations[Index] = StoreGeneration;
			bStoreChanged = true;
		}
	}

	return bStoreChanged;
}

void FFluxPrimeSnapshotSystem::ExecuteSystem(float DeltaTime,
	TArray<FFluxPrimeArchetypeDataStore>& DataStores)
{
	if (!HasAuthority || !IsAllDataValid || !Outbound || !Outbound->IsBound()) return;

	TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Snapshot_Systems);

	const float Cadence = FMath::Max(CycleFrequencyBuffer, KINDA_SMALL_NUMBER);
	CurrentTime += DeltaTime;
	if (CurrentTime < Cadence) return;

	CurrentTime = 0.0f;
	++NetworkTickCounter;
	LastSampleTime = World ? World->GetTimeSeconds() : LastSampleTime + DeltaTime;

	const bool bStoreCompacted = SyncStoreCompactionGenerations(DataStores);
	if (bStoreCompacted && !bExplicitCompactionBumpPending)
	{
		++CompactionGeneration;
	}
	bCompactionSyncTick = bPendingCompactionSync || bStoreCompacted;
	bPendingCompactionSync = false;
	bExplicitCompactionBumpPending = false;

	if (World && World->GetNetMode() == NM_ListenServer)
	{
		const UNetDriver* NetDriver = World->GetNetDriver();
		if (NetDriver && NetDriver->ClientConnections.IsEmpty())
		{
			bCompactionSyncTick = false;
			return;
		}
	}

	OnSnapshotTick(DataStores);

	const int32 BatchLimit = FMath::Max(MaxBandwidthBuffer, 1);

	if (RowStride <= 0)
	{
		// No serialized rows: still publish active counts so the client stays in sync.
		FlushCurrentBatch(0, DataStores);
		bCompactionSyncTick = false;
		return;
	}

	RowStaging.SetNumUninitialized(BatchLimit * RowStride);

	int32 Written = 0;
	const int32 ArchetypeCount = DataStores.Num();

	for (int32 Archetype = 0; Archetype < ArchetypeCount; ++Archetype)
	{
		const FFluxPrimeArchetypeDataStore& Store = DataStores[Archetype];
		const int32 RowLimit = FMath::Clamp(GetSendRowLimit(Store, Archetype), 0,
			FMath::Min(Store.GetActiveEntityCount(), Store.GetTotalEntityCount()));

		for (int32 Row = 0; Row < RowLimit; ++Row)
		{
			const FFluxPrimeSnapshotRowView View{ Archetype, Row, &Store };
			if (!WantsRow(View)) continue;

			if (Written >= BatchLimit)
			{
				FlushCurrentBatch(Written, DataStores);
				Written = 0;
				RowStaging.SetNumUninitialized(BatchLimit * RowStride);
			}

			WriteRow(RowStaging.GetData() + (static_cast<int64>(Written) * RowStride), View);
			++Written;
		}
	}

	FlushCurrentBatch(Written, DataStores);
	bCompactionSyncTick = false;
}

void FFluxPrimeSnapshotSystem::FlushCurrentBatch(int32 RowCount,
	TArray<FFluxPrimeArchetypeDataStore>& DataStores)
{
	const int32 Count = FMath::Clamp(RowCount, 0, FMath::Max(MaxBandwidthBuffer, 1));

	FFluxPrimeSnapshotEnvelope Envelope;
	Envelope.Sequence = ++SequenceCounter;
	Envelope.SampleTime = LastSampleTime;
	Envelope.CompactionGeneration = CompactionGeneration;
	++FlushedPayloadCount;

	const uint8* Rows = Count > 0 ? RowStaging.GetData() : nullptr;
	FlushBatch(TConstArrayView<uint8>(Rows, static_cast<int64>(Count) * RowStride), Count, Envelope, DataStores);
}

bool FFluxPrimeSnapshotSystem::ApplyPayload(TArray<FFluxPrimeArchetypeDataStore>& DataStores,
	const FInstancedStruct& Payload)
{
	if (!IsAllDataValid || !Payload.IsValid()) return false;

	FFluxPrimeSnapshotEnvelope Envelope;
	if (!ReadEnvelope(Payload, Envelope)) return false;

	// Unreliable multicast can arrive out of order. A payload whose sequence was already applied
	// carries older authoritative state than what the client holds, so drop it.
	if (Envelope.Sequence <= LastAppliedSequence)
	{
		++DroppedStalePayloads;
		return false;
	}

	LastAppliedSequence = Envelope.Sequence;
	bCompactionGenerationChangedOnApply = (Envelope.CompactionGeneration != LastAppliedCompactionGeneration);
	if (bCompactionGenerationChangedOnApply)
	{
		LastAppliedCompactionGeneration = Envelope.CompactionGeneration;
		OnClientCompactionGenerationChanged(DataStores, LastAppliedCompactionGeneration);
	}

	OnSnapshotApplied(DataStores, Payload);
	return true;
}

double FFluxPrimeSnapshotSystem::GetSampleArrivalTime() const
{
	return World ? static_cast<double>(World->GetTimeSeconds()) : 0.0;
}
