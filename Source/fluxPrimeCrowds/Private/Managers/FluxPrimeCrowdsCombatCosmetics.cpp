#include "Managers/FluxPrimeCrowdsManager.h"

#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "FluxPrimeCrowdsController.h"
#include "FluxPrimeCrowdsVFXSubsystem.h"
#include "Framework/Core/FluxPrimePauseWorldSubsystem.h"
#include "GameFramework/PlayerController.h"

namespace
{
	uint32 CosmeticRowKey(int32 Archetype, int32 Row)
	{
		return (static_cast<uint32>(Archetype) << 16) | static_cast<uint16>(Row);
	}

	bool AcceptBatchSequence(uint16 Sequence, TOptional<uint16>& LastSequence)
	{
		if (LastSequence.IsSet())
		{
			const uint16 Distance = static_cast<uint16>(Sequence - LastSequence.GetValue());
			if (Distance == 0 || Distance >= 0x8000) return false;
		}
		LastSequence = Sequence;
		return true;
	}
}

void UFluxPrimeCrowdsManager::ConfigureCombatCosmetics()
{
	DeathVFXSystem = nullptr;
	DeathVFXDataChannel = nullptr;
	DeathVFXPositionVariable = TEXT("Position");
	DeathVFXHeightOffset = 0.f;
	HitVFXMaxImpulseSpeed = MAX_uint16;

	const bool bClient = GetWorld() && GetWorld()->GetNetMode() == NM_Client;
	const auto* Module = ModuleFragments->FindByPredicate([](const FInstancedStruct& Fragment)
	{
		return Fragment.GetPtr<FFluxPrimeCrowdsSystemsModule>() != nullptr;
	});
	const auto* Configuration = Module ? Module->Get<FFluxPrimeCrowdsSystemsModule>().GetSystemsConfiguration() : nullptr;
	if (!Configuration) return;

	bool bFoundDeath = false;
	bool bFoundKnockback = false;
	for (const auto& Fragment : Configuration->SystemFragments)
	{
		if (const auto* Knockback = Fragment.GetPtr<FFluxPrimeCrowdsKnockbackSystem>();
			!bFoundKnockback && Knockback && Knockback->AvailableOnLocalServer)
		{
			bFoundKnockback = true;
			if (FMath::IsFinite(Knockback->MaxKnockbackSpeed))
			{
				HitVFXMaxImpulseSpeed = FMath::Clamp(Knockback->MaxKnockbackSpeed, 0.f, float(MAX_uint16));
			}
		}
		const auto* Notify = Fragment.GetPtr<FFluxPrimeCrowdsAnimationNotifySystem>();
		if (bFoundDeath || !Notify || !(bClient ? Notify->AvailableOnLocalClient : Notify->AvailableOnLocalServer)) continue;

		for (const FInstancedStruct& NotifyFragment : Notify->GetNotifyFragments())
		{
			const auto* Spawn = NotifyFragment.GetPtr<FFluxPrimeCrowdsNotifySpawnVFX>();
			if (!Spawn || !Spawn->UsesDeathVFXProfile()) continue;
			DeathVFXSystem = Spawn->VFXSystem;
			DeathVFXDataChannel = Spawn->DataChannel;
			DeathVFXPositionVariable = Spawn->PositionVariable;
			DeathVFXHeightOffset = FMath::IsFinite(Spawn->TraceHeightOffset) ? Spawn->TraceHeightOffset : 0.f;
			bFoundDeath = true;
			break;
		}
	}
}

void UFluxPrimeCrowdsManager::StageHitCosmetic(int32 Archetype, int32 Row, const FVector& Position,
	const FVector& Delta, double ImpulseSpeed)
{
	if (bCosmeticsShuttingDown || Archetype < 0 || Archetype > MAX_int8 || Row < 0 || Row >= MAX_int16
		|| Delta.ContainsNaN() || !FMath::IsFinite(ImpulseSpeed) || ImpulseSpeed <= UE_KINDA_SMALL_NUMBER) return;

	FFluxPrimeCrowdsHitCosmeticRecord Record;
	if (!FFluxPrimeCrowdsCosmeticPosition::TryEncode(Position, Record.Position))
	{
		UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Crowd hit cosmetics dropped an out-of-range position %s."), *Position.ToString());
		return;
	}
	Record.Flags = Record.HitVFX | Record.HitReaction;
	Record.ArchetypeIndex = static_cast<uint8>(Archetype);
	Record.DirectionYaw = Record.EncodeYaw(FMath::Atan2(Delta.Y, Delta.X));
	Record.ImpulseCmPerSec = static_cast<uint16>(FMath::RoundToInt32(FMath::Min(ImpulseSpeed, double(MAX_uint16))));

	if (!OutboundHitCosmetics.IsValid()) OutboundHitCosmetics.InitializeAs<FFluxPrimeCrowdsHitCosmeticBatchPayload>();
	auto& Batch = OutboundHitCosmetics.GetMutable<FFluxPrimeCrowdsHitCosmeticBatchPayload>();
	const uint32 Key = CosmeticRowKey(Archetype, Row);
	if (const int32* ExistingIndex = OutboundHitRows.Find(Key))
	{
		auto& Existing = Batch.Records[*ExistingIndex];
		Record.Flags |= Existing.Flags;
		Record.ImpulseCmPerSec = FMath::Max(Record.ImpulseCmPerSec, Existing.ImpulseCmPerSec);
		Existing = Record;
	}
	else if (Batch.Records.Num() < Batch.MaxRecords)
	{
		OutboundHitRows.Add(Key, Batch.Records.Add(Record));
	}
	else
	{
		UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Crowd hit cosmetics reached the per-tick cap (%d)."), Batch.MaxRecords);
		return;
	}
	UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Crowd hit cosmetics queued archetype %d row %d (%d staged)."),
		Archetype, Row, Batch.Records.Num());
}

void UFluxPrimeCrowdsManager::CaptureDeathVFX(int32 Archetype, int32 Row, const FVector& Location)
{
	UWorld* World = GetWorld();
	if (bCosmeticsShuttingDown || !World || World->bIsTearingDown || World->GetNetMode() == NM_Client
		|| !GetOwner() || !GetOwner()->HasAuthority() || UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)
		|| !DeathEmittedRows.IsValidIndex(Archetype) || !DeathEmittedRows[Archetype].IsValidIndex(Row)) return;

	TBitArray<>& Emitted = DeathEmittedRows[Archetype];
	const FVector Position = Location + FVector::UpVector * DeathVFXHeightOffset;
	if (Emitted[Row] || Position.ContainsNaN()) return;
	Emitted[Row] = true;

	const ENetMode Mode = World->GetNetMode();
	if ((Mode == NM_ListenServer || Mode == NM_DedicatedServer) && OutboundPayload.IsBound())
	{
		FFluxPrimeCrowdsDeathVFXRecord Record;
		if (FFluxPrimeCrowdsCosmeticPosition::TryEncode(Position, Record.Position))
		{
			OutboundDeathVFX.Add(Record);
		}
		else
		{
			UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Crowd death cosmetics dropped an out-of-range position %s."), *Position.ToString());
		}
	}

	if (Mode == NM_DedicatedServer || IsRunningDedicatedServer()) return;
	if (auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>())
	{
		VFX->Publish(DeathVFXSystem, DeathVFXDataChannel, DeathVFXPositionVariable, Position);
	}
}

void UFluxPrimeCrowdsManager::OnCosmeticRowRemoved(int32 Archetype, int32 RemovedRow, int32 TailRow)
{
	const uint32 RemovedKey = CosmeticRowKey(Archetype, RemovedRow);
	OutboundHitRows.Remove(RemovedKey);
	if (RemovedRow != TailRow)
	{
		int32 TailHitIndex;
		if (OutboundHitRows.RemoveAndCopyValue(CosmeticRowKey(Archetype, TailRow), TailHitIndex))
		{
			OutboundHitRows.Add(RemovedKey, TailHitIndex);
		}
	}

	if (!DeathEmittedRows.IsValidIndex(Archetype)) return;
	auto& Emitted = DeathEmittedRows[Archetype];
	if (!Emitted.IsValidIndex(RemovedRow) || !Emitted.IsValidIndex(TailRow)) return;
	Emitted[RemovedRow] = bool(Emitted[TailRow]);
	Emitted[TailRow] = false;
}

void UFluxPrimeCrowdsManager::ResetSpawnPresentation(int32 Archetype, int32 Row)
{
	if (DeathEmittedRows.IsValidIndex(Archetype) && DeathEmittedRows[Archetype].IsValidIndex(Row))
	{
		DeathEmittedRows[Archetype][Row] = false;
	}
	OutboundHitRows.Remove(CosmeticRowKey(Archetype, Row));
	ResetReactionCustomData(Archetype, Row);
}

bool UFluxPrimeCrowdsManager::IsCosmeticInView(const FVector& Position) const
{
	if (!FMath::IsFinite(CosmeticVFXMaxClientDistance) || CosmeticVFXMaxClientDistance <= 0.f) return true;
	const UWorld* World = GetWorld();
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	if (!GameInstance) return true;

	bool bHasView = false;
	const double MaxDistanceSquared = FMath::Square(double(CosmeticVFXMaxClientDistance));
	for (const ULocalPlayer* LocalPlayer : GameInstance->GetLocalPlayers())
	{
		const APlayerController* Controller = LocalPlayer ? LocalPlayer->GetPlayerController(World) : nullptr;
		if (!Controller || (!Controller->PlayerCameraManager && !Controller->GetPawn())) continue;

		FVector ViewLocation;
		FRotator ViewRotation;
		Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
		if (ViewLocation.ContainsNaN()) continue;
		bHasView = true;
		if (FVector::DistSquared(ViewLocation, Position) <= MaxDistanceSquared) return true;
	}
	return !bHasView;
}

void UFluxPrimeCrowdsManager::HandleHitCosmetic(const FInstancedStruct& Payload)
{
	UWorld* World = GetWorld();
	if (bCosmeticsShuttingDown || !World || World->bIsTearingDown || World->GetNetMode() != NM_Client) return;

	const auto* Batch = Payload.GetPtr<FFluxPrimeCrowdsHitCosmeticBatchPayload>();
	if (!Batch || !Batch->IsValid() || !AcceptBatchSequence(Batch->BatchSequence, LastHitCosmeticSequence))
	{
		UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Crowd hit cosmetics dropped an invalid or stale batch."));
		return;
	}
	if (UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)) return;

	UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Crowd hit cosmetics received batch %u (%d records)."),
		Batch->BatchSequence, Batch->Records.Num());
	auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
	bool bTryHitVFXPreWarm = true;
	auto* Systems = CanWriteReaction() ? FindModule<FFluxPrimeCrowdsSystemsModule>(CrowdsSystemModuleIndex) : nullptr;
	const auto* Snapshot = Systems ? Systems->GetSystem<FFluxPrimeCrowdsSnapshotSystem>() : nullptr;
	const float ReceiptTime = static_cast<float>(World->GetTimeSeconds());

	for (const auto& Record : Batch->Records)
	{
		const FVector Position = Record.Position.Decode();
		if (!IsCosmeticInView(Position))
		{
			UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Crowd hit cosmetics culled position %s."), *Position.ToString());
			continue;
		}

		const double Yaw = Record.DecodeYaw();
		if (VFX && HitVFXDataChannel && (Record.Flags & Record.HitVFX) != 0)
		{
			if (bTryHitVFXPreWarm && HitVFXSystem && !VFX->FindListener(HitVFXDataChannel))
			{
				VFX->PreWarmHitVFXListener(HitVFXSystem, HitVFXDataChannel);
			}
			bTryHitVFXPreWarm = false;
			// The sender encodes the planar direction and speed of AppliedVelocityDelta from ApplyHitKnockback.
			const float Speed = FMath::Min(float(Record.ImpulseCmPerSec), HitVFXMaxImpulseSpeed);
			const FVector Direction(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0);
			VFX->QueueHitVFX(HitVFXDataChannel,
				{Position + FVector::UpVector * HitVFXHeightOffset, Direction, Speed});
		}

		const int32 Archetype = Record.ArchetypeIndex;
		if (!Snapshot || (Record.Flags & Record.HitReaction) == 0
			|| !DataStores.IsValidIndex(Archetype) || !CrowdsComponents.IsValidIndex(Archetype)) continue;
		const auto* Component = CrowdsComponents[Archetype].Get();
		if (!IsValid(Component) || Component->NumCustomDataFloats < FluxPrimeCustomDataLayout::TotalCustomDataFloatCount) continue;

		const int32 Row = Snapshot->FindReactionRow(DataStores[Archetype], Archetype, Position,
			ReactionMatchMaxDistanceCm, ReactionAmbiguityMarginCm);
		if (Row == INDEX_NONE)
		{
			UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Crowd reaction dropped unmatched, stale, or ambiguous position %s in archetype %d."),
				*Position.ToString(), Archetype);
			continue;
		}
		WriteReactionCustomData(Archetype, Row, ReceiptTime, static_cast<float>(Yaw));
	}
}

void UFluxPrimeCrowdsManager::HandleDeathVFX(const FFluxPrimeCrowdsDeathVFXBatchPayload& Payload)
{
	UWorld* World = GetWorld();
	if (bCosmeticsShuttingDown || !World || World->bIsTearingDown || World->GetNetMode() != NM_Client
		|| !Payload.IsValid() || !AcceptBatchSequence(Payload.BatchSequence, LastDeathVFXSequence)
		|| UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)) return;

	auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
	if (!VFX || !DeathVFXSystem || !DeathVFXDataChannel) return;
	for (const auto& Record : Payload.Records)
	{
		const FVector Position = Record.Position.Decode();
		if (IsCosmeticInView(Position))
		{
			VFX->QueueDeathVFX(DeathVFXSystem, DeathVFXDataChannel, DeathVFXPositionVariable, Position);
		}
	}
}

bool UFluxPrimeCrowdsManager::TakeNextDeathBatch(int32& Offset, FFluxPrimeCrowdsDeathVFXBatchPayload& Batch)
{
	if (!OutboundDeathVFX.IsValidIndex(Offset)) return false;
	const int32 Count = FMath::Min(Batch.MaxRecords, OutboundDeathVFX.Num() - Offset);
	Batch.Records.Reset();
	Batch.Records.Append(OutboundDeathVFX.GetData() + Offset, Count);
	Batch.BatchSequence = ++NextDeathVFXSequence;
	Offset += Count;
	return true;
}

void UFluxPrimeCrowdsManager::FlushOutboundCosmetics()
{
	UWorld* World = GetWorld();
	if (bCosmeticsShuttingDown || !World || World->bIsTearingDown || UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)) return;
	auto* Hits = OutboundHitCosmetics.GetMutablePtr<FFluxPrimeCrowdsHitCosmeticBatchPayload>();
	if ((!Hits || Hits->Records.IsEmpty()) && OutboundDeathVFX.IsEmpty()) return;

	auto* Controller = Cast<AFluxPrimeCrowdsController>(GetOwner());
	const ENetMode Mode = World->GetNetMode();
	const UNetDriver* Driver = World->GetNetDriver();
	if (Controller && Controller->HasAuthority() && Controller->GetIsReplicated()
		&& (Mode == NM_ListenServer || Mode == NM_DedicatedServer) && Driver && !Driver->ClientConnections.IsEmpty())
	{
		if (Hits && !Hits->Records.IsEmpty() && OutboundPayload.IsBound())
		{
			++Hits->BatchSequence;
			UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Crowd hit cosmetics flushing batch %u (%d records)."),
				Hits->BatchSequence, Hits->Records.Num());
			DispatchPayload(OutboundHitCosmetics);
		}

		FFluxPrimeCrowdsDeathVFXBatchPayload Deaths;
		int32 Offset = 0;
		while (TakeNextDeathBatch(Offset, Deaths))
		{
			UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Crowd death cosmetics flushing batch %u (%d records)."),
				Deaths.BatchSequence, Deaths.Records.Num());
			Controller->MulticastDeathVFX(Deaths);
		}
	}

	if (Hits) Hits->Records.Reset();
	OutboundHitRows.Reset();
	OutboundDeathVFX.Reset();
}

void UFluxPrimeCrowdsManager::ClearPendingCosmetics()
{
	if (UWorld* World = GetWorld())
	{
		if (auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>())
		{
			VFX->DiscardPendingHitVFX(HitVFXDataChannel);
			VFX->DiscardPendingDeathVFX(DeathVFXDataChannel);
			VFX->DiscardPendingSpawnVFX(SpawnVFXDataChannel);
		}
	}
	OutboundHitCosmetics.Reset();
	OutboundHitRows.Reset();
	OutboundDeathVFX.Reset();
	DeathEmittedRows.Reset();
	LastHitCosmeticSequence.Reset();
	LastDeathVFXSequence.Reset();
}
