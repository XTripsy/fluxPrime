#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "StructUtils/InstancedStruct.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeSnapshotSystem.generated.h"

class UWorld;

/** Outbound payload sink. The base manager owns one and the controller binds it to the net manager. */
DECLARE_DELEGATE_OneParam(FOnFluxPrimePayload, const FInstancedStruct&);

/**
 * Header carried by every snapshot payload.
 *
 * Sequence is monotonic per sender and increments once per flushed batch, so a receiver can
 * discard a payload that arrived out of order. SampleTime is the sender's time when the batch was
 * captured; interpolation uses it as the sample timestamp and derives the interval from the
 * difference between consecutive samples.
 */
USTRUCT()
struct FLUXPRIME_API FFluxPrimeSnapshotEnvelope
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Sequence = 0;

	UPROPERTY()
	float SampleTime = 0.0f;

	/** Monotonic authoritative generation incremented when row compaction or row swaps occur. */
	UPROPERTY()
	int32 CompactionGeneration = 0;
};

/** Read-only description of one row handed to the relevancy and serialization hooks. */
struct FFluxPrimeSnapshotRowView
{
	int32 Archetype = INDEX_NONE;
	int32 Row = INDEX_NONE;
	const FFluxPrimeArchetypeDataStore* Store = nullptr;
};

/** Borrowed initialization inputs. Never retained past Initialized. */
struct FFluxPrimeSnapshotInitContext
{
	UWorld* World = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;
	FOnFluxPrimePayload* Outbound = nullptr;
	bool HasAuthority = false;
};

/**
 * Domain-neutral snapshot replication.
 *
 * ExecuteSystem is non-virtual and owns the whole pipeline: authority gate, cadence, batching,
 * archetype/row bounds safety, sequence stamps, and a reused byte staging buffer that never grows
 * after initialization. Domains supply only what is genuinely domain-specific through the hooks
 * below: which rows are relevant, how a row is serialized, how a batch becomes a payload, and how
 * an inbound payload is applied.
 *
 * Staging is a contiguous byte buffer with GetRowStride() bytes per row, written in place by
 * WriteRow. Rows are never allocated per entity: the buffer is sized once to
 * MaxBandwidthBuffer * GetRowStride().
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeSnapshotSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Snapshot; }

	/** Resolves context and stages the row buffer. Safe to call more than once. */
	void Initialized(const FFluxPrimeSnapshotInitContext& Context);

	/** Resets cadence, sequence counters, compaction tracking, and staged row buffers. */
	void ResetSnapshotState();

	/** Explicit notification that authoritative row compaction or row swapping occurred. */
	void NotifyCompaction(int32 Archetype = INDEX_NONE, int32 RowA = INDEX_NONE, int32 RowB = INDEX_NONE);

	/** Send pipeline. Owns authority gate, cadence, batching, compaction stamps, and bounds handling. */
	virtual void ExecuteSystem(float DeltaTime, TArray<FFluxPrimeArchetypeDataStore>& DataStores) override;

	/**
	 * Client apply entry point. Drops payloads whose sequence was already applied and then hands
	 * the payload to OnSnapshotApplied. Returns true when the payload was applied.
	 */
	bool ApplyPayload(TArray<FFluxPrimeArchetypeDataStore>& DataStores, const FInstancedStruct& Payload);

	int32 GetMaxBandwidthBuffer() const { return MaxBandwidthBuffer; }
	int32 GetLastAppliedSequence() const { return LastAppliedSequence; }
	int32 GetDroppedStalePayloads() const { return DroppedStalePayloads; }
	int32 GetFlushedPayloadCount() const { return FlushedPayloadCount; }
	int32 GetCompactionGeneration() const { return CompactionGeneration; }
	int32 GetLastAppliedCompactionGeneration() const { return LastAppliedCompactionGeneration; }
	bool IsCompactionSyncTick() const { return bCompactionSyncTick; }
	bool DidCompactionGenerationChangeOnApply() const { return bCompactionGenerationChangedOnApply; }

protected:
	/** Resolve buffers once, outside the per-archetype scan. */
	virtual void OnSnapshotInitialized(const FFluxPrimeSnapshotInitContext& Context) {}

	/** Called once per snapshot tick, before the row scan. Use for per-tick spatial refresh. */
	virtual void OnSnapshotTick(TArray<FFluxPrimeArchetypeDataStore>& DataStores) {}

	/** Called on authority when NotifyCompaction reports a row swap or compaction pass. */
	virtual void OnSnapshotCompaction(int32 Archetype, int32 RowA, int32 RowB) {}

	/** Called on clients before OnSnapshotApplied when the envelope's CompactionGeneration changed. */
	virtual void OnClientCompactionGenerationChanged(TArray<FFluxPrimeArchetypeDataStore>& DataStores,
		int32 NewGeneration) {}

	/** Bytes per staged row. Zero disables row collection but still flushes active counts. */
	virtual int32 GetRowStride() const { return 0; }

	/** Relevancy predicate. Default sends every active row. */
	virtual bool WantsRow(const FFluxPrimeSnapshotRowView& View) { return true; }

	/** Highest row index (exclusive) this archetype may send. Default is the active prefix. */
	virtual int32 GetSendRowLimit(const FFluxPrimeArchetypeDataStore& Store, int32 Archetype) const
	{
		return Store.GetActiveEntityCount();
	}

	/** Highest row index (exclusive) an inbound payload may reference. Default is the pool. */
	virtual int32 GetApplyRowLimit(const FFluxPrimeArchetypeDataStore& Store, int32 Archetype) const
	{
		return Store.GetTotalEntityCount();
	}

	/** Serialize one row into DstRow. DstRow points at GetRowStride() writable bytes. */
	virtual void WriteRow(uint8* DstRow, const FFluxPrimeSnapshotRowView& View) {}

	/** Turn a contiguous staged batch into a payload and dispatch it. */
	virtual void FlushBatch(TConstArrayView<uint8> Rows, int32 RowCount,
		const FFluxPrimeSnapshotEnvelope& Envelope,
		const TArray<FFluxPrimeArchetypeDataStore>& DataStores) {}

	/** Apply a payload that passed the sequence check. */
	virtual void OnSnapshotApplied(TArray<FFluxPrimeArchetypeDataStore>& DataStores,
		const FInstancedStruct& Payload) {}

	/** Read the envelope from a domain payload. Return false when the struct type does not match. */
	virtual bool ReadEnvelope(const FInstancedStruct& Payload, FFluxPrimeSnapshotEnvelope& Out) const
	{
		return false;
	}

	int32 GetNetworkTickCounter() const { return NetworkTickCounter; }
	float GetSnapshotSampleTime() const { return LastSampleTime; }

	/**
	 * Client time when the payload being applied landed. Interpolation uses it as the window
	 * origin, so it must come from a clock both sides can read (the client world clock), not from
	 * the sender's timestamp.
	 */
	double GetSampleArrivalTime() const;
	FOnFluxPrimePayload* GetOutboundSink() const { return Outbound; }

private:
	void FlushCurrentBatch(int32 RowCount, TArray<FFluxPrimeArchetypeDataStore>& DataStores);
	bool SyncStoreCompactionGenerations(const TArray<FFluxPrimeArchetypeDataStore>& DataStores);

	UPROPERTY(EditAnywhere, meta = (ToolTip = "Seconds between snapshot ticks. 0.033 is 30 Hz, which keeps the interpolation window above one 60 fps frame."))
	float CycleFrequencyBuffer = 0.033f;

	UPROPERTY(EditAnywhere, meta = (ToolTip = "Maximum rows per snapshot payload."))
	int32 MaxBandwidthBuffer = 128;

	UWorld* World = nullptr;
	FOnFluxPrimePayload* Outbound = nullptr;

	TArray<uint8> RowStaging;
	TArray<uint32> ObservedStoreCompactionGenerations;
	int32 RowStride = 0;

	float CurrentTime = 0.0f;
	float LastSampleTime = 0.0f;
	int32 NetworkTickCounter = 0;
	int32 SequenceCounter = 0;
	int32 LastAppliedSequence = 0;
	int32 DroppedStalePayloads = 0;
	int32 FlushedPayloadCount = 0;
	int32 CompactionGeneration = 0;
	int32 LastAppliedCompactionGeneration = 0;
	bool HasAuthority = false;
	bool bPendingCompactionSync = false;
	bool bExplicitCompactionBumpPending = false;
	bool bCompactionSyncTick = false;
	bool bCompactionGenerationChangedOnApply = false;
};
