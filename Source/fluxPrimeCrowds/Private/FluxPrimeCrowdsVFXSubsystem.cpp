#include "FluxPrimeCrowdsVFXSubsystem.h"

#include "Engine/World.h"
#include "Framework/Core/FluxPrimePauseWorldSubsystem.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAccessor.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraSystem.h"
#include <utility>

namespace
{
	const FName KnockbackPositionName(TEXT("Position"));
	const FName KnockbackDirectionName(TEXT("Direction"));
	const FName KnockbackImpulseSpeedName(TEXT("ImpulseSpeed"));

	bool HasKnockbackSchema(const UNiagaraDataChannelAsset* Asset)
	{
		const UNiagaraDataChannel* Channel = IsValid(Asset) ? Asset->Get() : nullptr;
		if (!IsValid(Channel) || !Channel->IsA<UNiagaraDataChannel_Global>()) return false;

		const auto Variables = Channel->GetVariables();
		if (Variables.Num() != 3) return false;
		const auto HasVariable = [&Variables](FName Name, const FNiagaraTypeDefinition& Type)
		{
			return Variables.ContainsByPredicate([Name, &Type](const FNiagaraDataChannelVariable& Variable)
			{
				return Variable.GetName() == Name && Variable.GetType() == Type;
			});
		};
		return HasVariable(KnockbackPositionName, FNiagaraTypeDefinition::GetPositionDef())
			&& HasVariable(KnockbackDirectionName, FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetVec3Def()))
			&& HasVariable(KnockbackImpulseSpeedName, FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetFloatDef()));
	}

	bool CanUseLocalVFX(const UWorld* World)
	{
		return IsValid(World) && !World->bIsTearingDown && !IsRunningDedicatedServer()
			&& World->GetNetMode() != NM_DedicatedServer;
	}
}

void UFluxPrimeCrowdsVFXSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UFluxPrimePauseWorldSubsystem>();
	Super::Initialize(Collection);
	FWorldDelegates::OnWorldTickStart.AddUObject(this, &ThisClass::OnWorldTickStart);
	FWorldDelegates::OnWorldPreActorTick.AddUObject(this, &ThisClass::OnWorldPreActorTick);
}

bool UFluxPrimeCrowdsVFXSubsystem::IsConfigurationValid(UNiagaraSystem* System,
	UNiagaraDataChannelAsset* Channel, FName PositionVariable)
{
	if (!IsValid(System) || !IsValid(Channel) || !IsValid(Channel->Get()) || PositionVariable.IsNone()) return false;
	// An origin listener cannot resolve arbitrary spatial islands.
	if (!Channel->Get()->IsA<UNiagaraDataChannel_Global>()) return false;
	int32 Matches = 0;
	for (const FNiagaraDataChannelVariable& Variable : Channel->Get()->GetVariables())
	{
		if (Variable.GetName() != PositionVariable) continue;
		if (Variable.GetType() != FNiagaraTypeDefinition::GetPositionDef()) return false;
		++Matches;
	}
	return Matches == 1;
}

UNiagaraComponent* UFluxPrimeCrowdsVFXSubsystem::FindListener(const UNiagaraDataChannelAsset* Channel) const
{
	for (const auto& Listener : Listeners)
	{
		if (Listener.Channel == Channel && IsValid(Listener.Component)) return Listener.Component;
	}
	return nullptr;
}

FFluxPrimeCrowdsVFXListener* UFluxPrimeCrowdsVFXSubsystem::FindListenerEntry(const UNiagaraDataChannelAsset* Channel)
{
	return Listeners.FindByPredicate([Channel](const auto& Listener) { return Listener.Channel == Channel; });
}

UNiagaraComponent* UFluxPrimeCrowdsVFXSubsystem::EnsureListener(UNiagaraSystem* System,
	UNiagaraDataChannelAsset* Channel, FName PositionVariable)
{
	check(IsInGameThread());
	UWorld* World = GetWorld();
	if (bShuttingDown || !CanUseLocalVFX(World)
		|| !IsConfigurationValid(System, Channel, PositionVariable))
	{
		return nullptr;
	}

	FFluxPrimeCrowdsVFXListener* Entry = FindListenerEntry(Channel);
	if (Entry && IsValid(Entry->Component)
		&& (Entry->Component->GetAsset() != System || Entry->PositionVariable != PositionVariable))
	{
		return nullptr;
	}

	UNiagaraComponent* Component = Entry ? Entry->Component.Get() : nullptr;
	if (!IsValid(Component))
	{
		Component = NewObject<UNiagaraComponent>(World, NAME_None, RF_Transient);
		Component->SetAsset(System);
		Component->SetAutoDestroy(false);
		Component->SetAutoActivate(false);
		Component->SetTickBehavior(ENiagaraTickBehavior::ForceTickLast);
		Component->RegisterComponentWithWorld(World);
		if (!Component->IsRegistered())
		{
			Component->DestroyComponent();
			if (Entry) Entry->Component = nullptr;
			return nullptr;
		}
		if (!Entry)
		{
			Entry = &Listeners.AddDefaulted_GetRef();
			Entry->Channel = Channel;
		}
		Entry->Component = Component;
		Entry->PositionVariable = PositionVariable;
		if (auto* Pause = World->GetSubsystem<UFluxPrimePauseWorldSubsystem>()) Pause->RegisterNiagaraComponent(Component);
		Component->Activate(true);
	}
	else
	{
		if (!Component->IsRegistered()) return nullptr;
		if (auto* Pause = World->GetSubsystem<UFluxPrimePauseWorldSubsystem>()) Pause->RegisterNiagaraComponent(Component);
		// Do not reset live particles when subsequent notifies arrive.
		if (Component->IsComplete()) Component->Activate(true);
	}
	return Component;
}

bool UFluxPrimeCrowdsVFXSubsystem::PreWarmListener(UNiagaraSystem* System,
	UNiagaraDataChannelAsset* Channel, FName PositionVariable)
{
	return EnsureListener(System, Channel, PositionVariable) != nullptr;
}

bool UFluxPrimeCrowdsVFXSubsystem::Publish(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel,
	FName PositionVariable, const FVector& Position)
{
	check(IsInGameThread());
	UWorld* World = GetWorld();
	if (!IsValid(World) || UFluxPrimePauseWorldSubsystem::IsWorldPaused(World) || Position.ContainsNaN())
	{
		return false;
	}

	const auto* Entry = FindListenerEntry(Channel);
	if (Entry && Entry->bKnockbackChannel) return false;

	UNiagaraComponent* Component = EnsureListener(System, Channel, PositionVariable);
	if (!IsValid(Component) || Component->IsPaused()) return false;

	return WritePositions(Channel, PositionVariable, MakeArrayView(&Position, 1));
}

bool UFluxPrimeCrowdsVFXSubsystem::WritePositions(UNiagaraDataChannelAsset* Channel, FName PositionVariable,
	TConstArrayView<FVector> Positions)
{
	if (Positions.IsEmpty()) return false;
	auto* Writer = UNiagaraDataChannelLibrary::WriteToNiagaraDataChannel(
		GetWorld(), Channel, FNiagaraDataChannelSearchParameters(Positions[0]), Positions.Num(),
		false, true, true, TEXT("FluxPrime.NotifySpawnVFX"));
	if (!Writer) return false;
	for (int32 Index = 0; Index < Positions.Num(); ++Index)
	{
		Writer->WritePosition(PositionVariable, Index, Positions[Index]);
	}
	PublishCount += Positions.Num();
	return true;
}

bool UFluxPrimeCrowdsVFXSubsystem::QueueDeathVFX(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel,
	FName PositionVariable, const FVector& Position)
{
	check(IsInGameThread());
	if (!CanUseLocalVFX(GetWorld()) || UFluxPrimePauseWorldSubsystem::IsWorldPaused(GetWorld())
		|| Position.ContainsNaN()) return false;

	const auto* Existing = FindListenerEntry(Channel);
	if (Existing && Existing->bKnockbackChannel) return false;
	auto* Component = EnsureListener(System, Channel, PositionVariable);
	if (!Component || Component->IsPaused()) return false;

	FindListenerEntry(Channel)->PendingDeathPositions.Add(Position);
	return true;
}

bool UFluxPrimeCrowdsVFXSubsystem::PreWarmKnockbackListener(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel)
{
	check(IsInGameThread());
	if (!CanUseLocalVFX(GetWorld()) || !HasKnockbackSchema(Channel)
		|| !EnsureListener(System, Channel, KnockbackPositionName)) return false;

	FindListenerEntry(Channel)->bKnockbackChannel = true;
	return true;
}

bool UFluxPrimeCrowdsVFXSubsystem::QueueKnockback(
	const UNiagaraDataChannelAsset* Channel, const FFluxPrimeCrowdsKnockbackVFXRecord& Record)
{
	check(IsInGameThread());
	const UWorld* World = GetWorld();
	if (bShuttingDown || !CanUseLocalVFX(World) || UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)
		|| Record.Position.ContainsNaN() || Record.Direction.ContainsNaN() || !FMath::IsFinite(Record.ImpulseSpeed)
		|| Record.ImpulseSpeed <= UE_KINDA_SMALL_NUMBER || Record.ImpulseSpeed > MAX_flt) return false;

	const FVector Direction = Record.Direction.GetSafeNormal2D();
	if (Direction.IsNearlyZero()) return false;

	auto* Entry = FindListenerEntry(Channel);
	if (!Entry || !Entry->bKnockbackChannel || !IsValid(Entry->Component) || !Entry->Component->IsRegistered()
		|| Entry->Component->IsPaused()) return false;

	Entry->PendingKnockback.Add({ Record.Position, Direction, Record.ImpulseSpeed });
	return true;
}

void UFluxPrimeCrowdsVFXSubsystem::DiscardPendingKnockback(const UNiagaraDataChannelAsset* Channel)
{
	check(IsInGameThread());
	if (auto* Entry = FindListenerEntry(Channel)) Entry->PendingKnockback.Reset();
}

void UFluxPrimeCrowdsVFXSubsystem::DiscardPendingDeathVFX(const UNiagaraDataChannelAsset* Channel)
{
	check(IsInGameThread());
	if (auto* Entry = FindListenerEntry(Channel)) Entry->PendingDeathPositions.Reset();
}

void UFluxPrimeCrowdsVFXSubsystem::OnWorldTickStart(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	if (World != GetWorld() || (!World->bIsTearingDown && !UFluxPrimePauseWorldSubsystem::IsWorldPaused(World))) return;

	for (auto& Entry : Listeners)
	{
		Entry.PendingKnockback.Reset();
		Entry.PendingDeathPositions.Reset();
	}
}

void UFluxPrimeCrowdsVFXSubsystem::OnWorldPreActorTick(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	if (World != GetWorld() || bShuttingDown) return;

	for (auto& Entry : Listeners)
	{
		ON_SCOPE_EXIT
		{
			Entry.PendingKnockback.Reset();
			Entry.PendingDeathPositions.Reset();
		};
		auto& Records = Entry.PendingKnockback;
		if (Records.IsEmpty() && Entry.PendingDeathPositions.IsEmpty()) continue;

		if (!CanUseLocalVFX(World) || UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)
			|| !IsValid(Entry.Component) || !Entry.Component->IsRegistered() || Entry.Component->IsPaused()) continue;

		if (!Entry.PendingDeathPositions.IsEmpty() && !Entry.bKnockbackChannel
			&& IsConfigurationValid(Entry.Component->GetAsset(), Entry.Channel, Entry.PositionVariable))
		{
			WritePositions(Entry.Channel, Entry.PositionVariable, Entry.PendingDeathPositions);
		}
		if (Records.IsEmpty() || !HasKnockbackSchema(Entry.Channel)) continue;

		UNiagaraDataChannelWriter* Writer = nullptr;
#if WITH_DEV_AUTOMATION_TESTS
		++KnockbackWriteAttempts;
		if (!std::exchange(bFailNextKnockbackWrite, false))
#endif
		{
			// Niagara has begun the frame and actor tick groups have not run yet. The spawn reader is CPU-side.
			Writer = UNiagaraDataChannelLibrary::WriteToNiagaraDataChannel(
				World, Entry.Channel, FNiagaraDataChannelSearchParameters(Records[0].Position), Records.Num(),
				false, true, false, TEXT("FluxPrime.KnockbackVFX"));
		}
		if (!Writer) continue;

		for (int32 Index = 0; Index < Records.Num(); ++Index)
		{
			const auto& Record = Records[Index];
			Writer->WritePosition(KnockbackPositionName, Index, Record.Position);
			Writer->WriteVector(KnockbackDirectionName, Index, Record.Direction);
			Writer->WriteFloat(KnockbackImpulseSpeedName, Index, Record.ImpulseSpeed);
			UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Knockback NDC %s: Position=%s Direction=%s ImpulseSpeed=%.6f cm/s"),
				*Entry.Channel->GetName(), *Record.Position.ToString(), *Record.Direction.ToString(), Record.ImpulseSpeed);
		}
		PublishCount += Records.Num();
	}
}

void UFluxPrimeCrowdsVFXSubsystem::ShutdownListeners()
{
	check(IsInGameThread());
	for (auto& Listener : Listeners)
	{
		if (auto* Pause = GetWorld() ? GetWorld()->GetSubsystem<UFluxPrimePauseWorldSubsystem>() : nullptr)
			Pause->UnregisterNiagaraComponent(Listener.Component);
		if (IsValid(Listener.Component)) Listener.Component->DestroyComponent();
	}
	Listeners.Reset();
}

void UFluxPrimeCrowdsVFXSubsystem::Deinitialize()
{
	bShuttingDown = true;
	FWorldDelegates::OnWorldTickStart.RemoveAll(this);
	FWorldDelegates::OnWorldPreActorTick.RemoveAll(this);
	ShutdownListeners();
	Super::Deinitialize();
}
