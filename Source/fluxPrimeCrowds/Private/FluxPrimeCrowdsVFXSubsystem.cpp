#include "FluxPrimeCrowdsVFXSubsystem.h"
#include "fluxPrime.h"

#include "Engine/World.h"
#include "Framework/Core/FluxPrimePauseWorldSubsystem.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAccessor.h"
#include "NiagaraDataChannelHandler.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraSystem.h"
#include <utility>

const TCHAR* LexToString(EFluxPrimeSpawnVFXReason Reason)
{
	static constexpr const TCHAR* Names[] = {
		TEXT("None"), TEXT("ModulesNotInitialized"), TEXT("CosmeticShutdown"), TEXT("NoWorld"),
		TEXT("TearingDown"), TEXT("DedicatedServer"), TEXT("CannotRender"), TEXT("WorldPaused"),
		TEXT("SystemNull"), TEXT("ChannelNull"), TEXT("SubsystemMissing"), TEXT("ListenServerReceive"),
		TEXT("NonFinitePosition"), TEXT("InvalidSchema"), TEXT("ListenerMissing"), TEXT("ListenerKindMismatch"),
		TEXT("ListenerSystemMismatch"), TEXT("ListenerPositionMismatch"), TEXT("ListenerPaused"), TEXT("ListenerUnregistered"),
		TEXT("ComponentRegistrationFailed"), TEXT("ActivationInactive"), TEXT("OverBudget"), TEXT("GetDataChannelFailed"),
		TEXT("GetDataChannelInstanceFailed"), TEXT("WriterAcquisitionFailed"), TEXT("PositionWriterFailed"), TEXT("InjectedWriterFailure")
	};
	static_assert(UE_ARRAY_COUNT(Names) == static_cast<uint8>(EFluxPrimeSpawnVFXReason::Count));
	return Names[static_cast<uint8>(Reason)];
}

namespace
{
	using ESpawnReason = EFluxPrimeSpawnVFXReason;
	const FName SpawnPositionName(TEXT("Position"));
	const FName HitVFXPositionName(TEXT("Position"));
	const FName HitVFXDirectionName(TEXT("Direction"));
	const FName HitVFXImpulseSpeedName(TEXT("ImpulseSpeed"));
	const FName AbilityPositionName(TEXT("Position"));
	const FName MeleeDirectionName(TEXT("Direction"));
	const FName ImpactNormalName(TEXT("Normal"));
	const FName ImpactHitTypeName(TEXT("HitType"));
	const FString NotifyWriteSource(TEXT("FluxPrime.NotifySpawnVFX"));
	const FString SpawnWriteSource(TEXT("FluxPrime.SpawnVFX"));

	bool HasSpawnSchema(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel)
	{
		return UFluxPrimeCrowdsVFXSubsystem::IsConfigurationValid(System, Channel, SpawnPositionName)
			&& Channel->Get()->GetVariables().Num() == 1;
	}

	FString DescribeSpawnSchema(const UNiagaraDataChannelAsset* Asset)
	{
		const auto* Channel = IsValid(Asset) ? Asset->Get() : nullptr;
		TArray<FString> Variables;
		if (IsValid(Channel))
		{
			for (const auto& Variable : Channel->GetVariables())
			{
				const auto& Type = Variable.GetType();
				Variables.Add(FString::Printf(TEXT("%s:%s"), *Variable.GetName().ToString(),
					Type.IsValid() ? *Type.GetName() : TEXT("Invalid")));
			}
		}
		return FString::Printf(TEXT("Class=%s Variables=%d [%s] Expected=Global 1 [Position:NiagaraPosition]"),
			IsValid(Channel) ? *Channel->GetClass()->GetName() : TEXT("None"), Variables.Num(), *FString::Join(Variables, TEXT(", ")));
	}

	bool HasHitVFXSchema(const UNiagaraDataChannelAsset* Asset)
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
		return HasVariable(HitVFXPositionName, FNiagaraTypeDefinition::GetPositionDef())
			&& HasVariable(HitVFXDirectionName, FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetVec3Def()))
			&& HasVariable(HitVFXImpulseSpeedName, FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetFloatDef()));
	}

	bool CanUseLocalVFX(const UWorld* World)
	{
		return IsValid(World) && !World->bIsTearingDown && !IsRunningDedicatedServer()
			&& World->GetNetMode() != NM_DedicatedServer;
	}

	bool HasAbilityVFXSchema(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel,
		EFluxPrimeCrowdsAbilityVFX Kind)
	{
		if (Kind == EFluxPrimeCrowdsAbilityVFX::None
			|| !UFluxPrimeCrowdsVFXSubsystem::IsConfigurationValid(System, Channel, AbilityPositionName)) return false;

		const bool bImpact = Kind == EFluxPrimeCrowdsAbilityVFX::ProjectileImpact;
		const auto Variables = Channel->Get()->GetVariables();
		if (Variables.Num() != (bImpact ? 3 : 2)) return false;

		const auto HasVariable = [&Variables](FName Name, const FNiagaraTypeDefinition& Type)
		{
			return Variables.ContainsByPredicate([Name, &Type](const FNiagaraDataChannelVariable& Variable)
			{
				return Variable.GetName() == Name && Variable.GetType() == Type;
			});
		};
		return HasVariable(bImpact ? ImpactNormalName : MeleeDirectionName,
			FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetVec3Def()))
			&& (!bImpact || HasVariable(ImpactHitTypeName, FNiagaraTypeDefinition::GetIntDef()));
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
	UNiagaraDataChannelAsset* Channel, FName PositionVariable, bool bSpawnChannel, ESpawnReason* OutReason,
	EFluxPrimeCrowdsAbilityVFX AbilityKind)
{
	check(IsInGameThread());
	const auto Reject = [&](ESpawnReason Reason, const TCHAR* Detail = TEXT("")) -> UNiagaraComponent*
	{
		if (OutReason) *OutReason = Reason;
		if (bSpawnChannel) LogSpawnVFXRejection(TEXT("EnsureListener"), Reason, Channel, System, Detail);
		return nullptr;
	};
	UWorld* World = GetWorld();
	if (bShuttingDown || !CanUseLocalVFX(World)
		|| !IsConfigurationValid(System, Channel, PositionVariable))
	{
		if (!bSpawnChannel) return nullptr;
		const ESpawnReason Reason = GetSpawnVFXWorldRejection(World);
		return Reason != ESpawnReason::None ? Reject(Reason) : Reject(ESpawnReason::InvalidSchema, *DescribeSpawnSchema(Channel));
	}

	FFluxPrimeCrowdsVFXListener* Entry = FindListenerEntry(Channel);
	if (Entry && (Entry->bSpawnChannel != bSpawnChannel || Entry->AbilityVFXKind != AbilityKind))
	{
		if (!bSpawnChannel) return nullptr;
		return Reject(ESpawnReason::ListenerKindMismatch, *FString::Printf(
			TEXT("ExistingSystem=%s ExistingbSpawnChannel=%s RequestedbSpawnChannel=true"),
			*GetPathNameSafe(IsValid(Entry->Component) ? Entry->Component->GetAsset() : nullptr), Entry->bSpawnChannel ? TEXT("true") : TEXT("false")));
	}
	if (Entry && IsValid(Entry->Component)
		&& (Entry->Component->GetAsset() != System || Entry->PositionVariable != PositionVariable))
	{
		if (!bSpawnChannel) return nullptr;
		return Reject(Entry->Component->GetAsset() != System ? ESpawnReason::ListenerSystemMismatch : ESpawnReason::ListenerPositionMismatch,
			*FString::Printf(TEXT("ExpectedSystem=%s RequestedSystem=%s ExistingPosition=%s RequestedPosition=%s"),
				*GetPathNameSafe(Entry->Component->GetAsset()), *GetPathNameSafe(System), *Entry->PositionVariable.ToString(), *PositionVariable.ToString()));
	}

	UNiagaraComponent* Component = Entry ? Entry->Component.Get() : nullptr;
	bool bActivationAttempted = false;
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
			return bSpawnChannel ? Reject(ESpawnReason::ComponentRegistrationFailed) : nullptr;
		}
		if (!Entry)
		{
			Entry = &Listeners.AddDefaulted_GetRef();
			Entry->Channel = Channel;
			Entry->bSpawnChannel = bSpawnChannel;
			Entry->AbilityVFXKind = AbilityKind;
		}
		Entry->Component = Component;
		Entry->PositionVariable = PositionVariable;
		if (auto* Pause = World->GetSubsystem<UFluxPrimePauseWorldSubsystem>()) Pause->RegisterNiagaraComponent(Component);
		Component->Activate(true);
		bActivationAttempted = bSpawnChannel;
	}
	else
	{
		if (!Component->IsRegistered()) return bSpawnChannel ? Reject(ESpawnReason::ListenerUnregistered) : nullptr;
		if (auto* Pause = World->GetSubsystem<UFluxPrimePauseWorldSubsystem>()) Pause->RegisterNiagaraComponent(Component);
		// Do not reset live particles when subsequent notifies arrive.
		if (Component->IsComplete())
		{
			Component->Activate(true);
			bActivationAttempted = bSpawnChannel;
		}
	}
	if (bActivationAttempted && !Component->IsActive() && !UFluxPrimePauseWorldSubsystem::IsWorldPaused(World))
	{
		LogSpawnVFXRejection(TEXT("EnsureListener"), ESpawnReason::ActivationInactive, Channel, System,
			*FString::Printf(TEXT("ExecutionState=%s (activation can be deferred)"), *UEnum::GetValueAsString(Component->GetExecutionState())));
	}
	return Component;
}

bool UFluxPrimeCrowdsVFXSubsystem::PreWarmListener(UNiagaraSystem* System,
	UNiagaraDataChannelAsset* Channel, FName PositionVariable)
{
	return EnsureListener(System, Channel, PositionVariable) != nullptr;
}

ESpawnReason UFluxPrimeCrowdsVFXSubsystem::GetSpawnVFXWorldRejection(const UWorld* World) const
{
	if (bShuttingDown) return ESpawnReason::CosmeticShutdown;
	if (!IsValid(World)) return ESpawnReason::NoWorld;
	if (World->bIsTearingDown) return ESpawnReason::TearingDown;
	if (IsRunningDedicatedServer() || World->GetNetMode() == NM_DedicatedServer) return ESpawnReason::DedicatedServer;
	bool bCanRender = FApp::CanEverRender();
#if WITH_AUTOMATION_TESTS && WITH_DEV_AUTOMATION_TESTS
	bCanRender = SpawnRenderingOverride.Get(bCanRender);
#endif
	return bCanRender ? ESpawnReason::None : ESpawnReason::CannotRender;
}

void UFluxPrimeCrowdsVFXSubsystem::LogSpawnVFXRejection(const TCHAR* Stage, ESpawnReason Reason,
	const UNiagaraDataChannelAsset* Channel, const UNiagaraSystem* System, const TCHAR* Detail)
{
	static_assert(static_cast<uint8>(ESpawnReason::Count) <= 64);
	const uint64 Bit = uint64(1) << static_cast<uint8>(Reason);
	uint64& LoggedReasons = SpawnLoggedReasons.FindOrAdd(FObjectKey(Channel));
	if (LoggedReasons & Bit) return;
	LoggedReasons |= Bit;

	if (Reason == ESpawnReason::DedicatedServer || Reason == ESpawnReason::CannotRender || Reason == ESpawnReason::OverBudget)
	{
		UE_LOG(LogFluxPrime, Verbose, TEXT("[SpawnVFX] %s Reason=%s Channel=%s System=%s %s"),
			Stage, LexToString(Reason), *GetPathNameSafe(Channel), *GetPathNameSafe(System), Detail);
	}
	else
	{
		UE_LOG(LogFluxPrime, Warning, TEXT("[SpawnVFX] %s Reason=%s Channel=%s System=%s %s"),
			Stage, LexToString(Reason), *GetPathNameSafe(Channel), *GetPathNameSafe(System), Detail);
	}
}

bool UFluxPrimeCrowdsVFXSubsystem::PreWarmSpawnListener(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel,
	ESpawnReason* OutReason)
{
	check(IsInGameThread());
	const UWorld* World = GetWorld();
	ESpawnReason Reason = GetSpawnVFXWorldRejection(World);
	if (Reason == ESpawnReason::None)
	{
		if (!IsValid(System)) Reason = ESpawnReason::SystemNull;
		else if (!IsValid(Channel)) Reason = ESpawnReason::ChannelNull;
		else if (!HasSpawnSchema(System, Channel)) Reason = ESpawnReason::InvalidSchema;
	}
	if (OutReason) *OutReason = Reason;
	if (Reason != ESpawnReason::None)
	{
		LogSpawnVFXRejection(TEXT("PreWarmSpawnListener"), Reason, Channel, System,
			Reason == ESpawnReason::InvalidSchema ? *DescribeSpawnSchema(Channel) : TEXT(""));
		return false;
	}

	if (UFluxPrimePauseWorldSubsystem::IsWorldPaused(World))
	{
		LogSpawnVFXRejection(TEXT("PreWarmSpawnListener"), ESpawnReason::WorldPaused, Channel, System, TEXT("Listener registration continues while paused"));
	}
	const auto* Component = EnsureListener(System, Channel, SpawnPositionName, true, OutReason);
	if (!Component) return false;
	const FObjectKey Key(Channel);
	if (!SpawnLoggedListeners.Contains(Key))
	{
		SpawnLoggedListeners.Add(Key);
		UE_LOG(LogFluxPrime, Verbose, TEXT("[SpawnVFX] Listener ready Channel=%s System=%s NetMode=%s bIsRegistered=%d IsActive=%d ExecutionState=%s KeepPreviousFrameData=%d FinalWriteTickGroup=%s"),
			*GetPathNameSafe(Channel), *GetPathNameSafe(System), *ToString(World->GetNetMode()), Component->IsRegistered(), Component->IsActive(),
			*UEnum::GetValueAsString(Component->GetExecutionState()), Channel->Get()->KeepPreviousFrameData(),
			*UEnum::GetValueAsString(Channel->Get()->GetFinalWriteTickGroup()));
	}
	return true;
}

bool UFluxPrimeCrowdsVFXSubsystem::QueueSpawnVFX(const UNiagaraSystem* System, const UNiagaraDataChannelAsset* Channel,
	const FVector& Position, int32 MaxRecordsPerTick, ESpawnReason* OutReason)
{
	check(IsInGameThread());
	const auto Reject = [&](ESpawnReason Reason)
	{
		if (OutReason) *OutReason = Reason;
		else LogSpawnVFXRejection(TEXT("QueueSpawnVFX"), Reason, Channel, System);
		return false;
	};
	const UWorld* World = GetWorld();
	const ESpawnReason WorldRejection = GetSpawnVFXWorldRejection(World);
	if (WorldRejection != ESpawnReason::None) return Reject(WorldRejection);
	if (UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)) return Reject(ESpawnReason::WorldPaused);
	if (Position.ContainsNaN()) return Reject(ESpawnReason::NonFinitePosition);

	auto* Entry = FindListenerEntry(Channel);
	if (!Entry) return Reject(Channel ? ESpawnReason::ListenerMissing : ESpawnReason::ChannelNull);
	if (!Entry->bSpawnChannel) return Reject(ESpawnReason::ListenerKindMismatch);
	if (!IsValid(Entry->Component)) return Reject(ESpawnReason::ListenerMissing);
	if (!Entry->Component->IsRegistered()) return Reject(ESpawnReason::ListenerUnregistered);
	if (Entry->Component->GetAsset() != System) return Reject(System ? ESpawnReason::ListenerSystemMismatch : ESpawnReason::SystemNull);
	if (Entry->Component->IsPaused()) return Reject(ESpawnReason::ListenerPaused);

	if (MaxRecordsPerTick > 0 && Entry->PendingSpawnPositions.Num() >= MaxRecordsPerTick)
	{
		++Entry->DroppedSpawnPositions;
		return Reject(ESpawnReason::OverBudget);
	}
	Entry->PendingSpawnPositions.Add(Position);
	if (OutReason) *OutReason = ESpawnReason::None;
	return true;
}

void UFluxPrimeCrowdsVFXSubsystem::DiscardPendingSpawnVFX(const UNiagaraDataChannelAsset* Channel)
{
	check(IsInGameThread());
	if (auto* Entry = FindListenerEntry(Channel)) DiscardSpawnBatch(*Entry, TEXT("ManagerEndPlay"));
}

void UFluxPrimeCrowdsVFXSubsystem::DiscardSpawnBatch(FFluxPrimeCrowdsVFXListener& Entry, const TCHAR* Reason)
{
	if (!Entry.PendingSpawnPositions.IsEmpty())
	{
		UE_LOG(LogFluxPrime, Verbose, TEXT("[SpawnVFX] Discard Channel=%s DiscardedCount=%d Reason=%s"),
			*GetPathNameSafe(Entry.Channel.Get()), Entry.PendingSpawnPositions.Num(), Reason);
	}
	Entry.ResetPendingSpawnVFX();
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
	if (Entry && Entry->bHitVFXChannel) return false;

	UNiagaraComponent* Component = EnsureListener(System, Channel, PositionVariable);
	if (!IsValid(Component) || Component->IsPaused()) return false;

	return WritePositions(Channel, PositionVariable, MakeArrayView(&Position, 1), true, NotifyWriteSource);
}

bool UFluxPrimeCrowdsVFXSubsystem::WritePositions(UNiagaraDataChannelAsset* Channel, FName PositionVariable,
	TConstArrayView<FVector> Positions, bool bVisibleToGPU, const FString& DebugSource)
{
	if (Positions.IsEmpty()) return false;
	auto* Writer = UNiagaraDataChannelLibrary::WriteToNiagaraDataChannel(
		GetWorld(), Channel, FNiagaraDataChannelSearchParameters(Positions[0]), Positions.Num(),
		false, true, bVisibleToGPU, DebugSource);
	if (!Writer) return false;
	for (int32 Index = 0; Index < Positions.Num(); ++Index)
	{
		Writer->WritePosition(PositionVariable, Index, Positions[Index]);
	}
	PublishCount += Positions.Num();
	return true;
}

ESpawnReason UFluxPrimeCrowdsVFXSubsystem::WriteSpawnBatch(UWorld* World, const FFluxPrimeCrowdsVFXListener& Entry)
{
	const auto& Positions = Entry.PendingSpawnPositions;
	// Use the same steps as WriteToNiagaraDataChannel to identify which step failed without retrying.
	auto* Handler = UNiagaraDataChannelLibrary::GetNiagaraDataChannel(World, Entry.Channel);
	if (!Handler) return ESpawnReason::GetDataChannelFailed;
	auto* Writer = Handler->GetDataChannelWriter();
	if (!Writer) return ESpawnReason::WriterAcquisitionFailed;
	if (!Writer->InitWrite(FNiagaraDataChannelSearchParameters(Positions[0]), Positions.Num(), false, true, false, SpawnWriteSource))
	{
		// For a positive count, UE 5.6 InitWrite returns false when FindData cannot resolve the channel instance.
		return ESpawnReason::GetDataChannelInstanceFailed;
	}

	// WritePosition returns void. Check the public layout for the field it looks up and keep the original writes.
	const auto Layout = Handler->GetDataChannel()->GetLayoutInfo();
	const bool bHasPosition = Layout && Layout->GetGameDataLayout().VariableIndices.Contains(
		FNiagaraVariableBase(FNiagaraTypeDefinition::GetPositionDef(), SpawnPositionName));
	for (int32 Index = 0; Index < Positions.Num(); ++Index)
	{
		Writer->WritePosition(SpawnPositionName, Index, Positions[Index]);
	}
	PublishCount += Positions.Num();
	return bHasPosition ? ESpawnReason::None : ESpawnReason::PositionWriterFailed;
}

void UFluxPrimeCrowdsVFXSubsystem::FlushSpawnVFX(UWorld* World, FFluxPrimeCrowdsVFXListener& Entry)
{
	const int32 QueuedCount = Entry.PendingSpawnPositions.Num();
	if (QueuedCount == 0) return;

	ON_SCOPE_EXIT { Entry.ResetPendingSpawnVFX(); };
	const bool bHasComponent = IsValid(Entry.Component);
	const bool bRegistered = bHasComponent && Entry.Component->IsRegistered();
	const bool bComponentPaused = bHasComponent && Entry.Component->IsPaused();
	const bool bWorldPaused = UFluxPrimePauseWorldSubsystem::IsWorldPaused(World);
	auto* System = bHasComponent ? Entry.Component->GetAsset() : nullptr;
	ESpawnReason Reason = GetSpawnVFXWorldRejection(World);
	if (Reason == ESpawnReason::None)
	{
		if (bWorldPaused) Reason = ESpawnReason::WorldPaused;
		else if (!bHasComponent) Reason = ESpawnReason::ListenerMissing;
		else if (!bRegistered) Reason = ESpawnReason::ListenerUnregistered;
		else if (bComponentPaused) Reason = ESpawnReason::ListenerPaused;
		else if (!HasSpawnSchema(System, Entry.Channel)) Reason = ESpawnReason::InvalidSchema;
	}
	if (Reason == ESpawnReason::None)
	{
#if WITH_DEV_AUTOMATION_TESTS
		++SpawnWriteAttempts;
		if (std::exchange(bFailNextSpawnWrite, false)) Reason = ESpawnReason::InjectedWriterFailure;
		else
#endif
		{
			Reason = WriteSpawnBatch(World, Entry);
		}
	}
	if (Reason != ESpawnReason::None)
	{
		LogSpawnVFXRejection(TEXT("FlushSpawnVFX"), Reason, Entry.Channel, System,
			Reason == ESpawnReason::InvalidSchema ? *DescribeSpawnSchema(Entry.Channel) : TEXT(""));
	}
	const bool bWritten = Reason == ESpawnReason::None;
	UE_LOG(LogFluxPrime, Verbose, TEXT("[SpawnVFX] Flush Channel=%s System=%s GFrameCounter=%llu NetMode=%s Queued=%d Flushed=%d DroppedOverBudget=%llu WriterAcquired=%s FirstPos=%s bIsRegistered=%d IsActive=%d bPaused=%d Reason=%s"),
		*GetPathNameSafe(Entry.Channel.Get()), *GetPathNameSafe(System), GFrameCounter, *ToString(World->GetNetMode()), QueuedCount,
		bWritten ? QueuedCount : 0, Entry.DroppedSpawnPositions, (bWritten || Reason == ESpawnReason::PositionWriterFailed) ? TEXT("true") : TEXT("false"),
		*Entry.PendingSpawnPositions[0].ToString(), bRegistered, bHasComponent && Entry.Component->IsActive(), bWorldPaused || bComponentPaused, LexToString(Reason));
}

bool UFluxPrimeCrowdsVFXSubsystem::QueueDeathVFX(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel,
	FName PositionVariable, const FVector& Position)
{
	check(IsInGameThread());
	if (!CanUseLocalVFX(GetWorld()) || UFluxPrimePauseWorldSubsystem::IsWorldPaused(GetWorld())
		|| Position.ContainsNaN()) return false;

	const auto* Existing = FindListenerEntry(Channel);
	if (Existing && Existing->bHitVFXChannel) return false;
	auto* Component = EnsureListener(System, Channel, PositionVariable);
	if (!Component || Component->IsPaused()) return false;

	FindListenerEntry(Channel)->PendingDeathPositions.Add(Position);
	return true;
}

bool UFluxPrimeCrowdsVFXSubsystem::PreWarmHitVFXListener(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel)
{
	check(IsInGameThread());
	if (!CanUseLocalVFX(GetWorld()) || !HasHitVFXSchema(Channel)
		|| !EnsureListener(System, Channel, HitVFXPositionName)) return false;

	FindListenerEntry(Channel)->bHitVFXChannel = true;
	return true;
}

bool UFluxPrimeCrowdsVFXSubsystem::QueueHitVFX(
	const UNiagaraDataChannelAsset* Channel, const FFluxPrimeCrowdsHitVFXRecord& Record)
{
	check(IsInGameThread());
	const UWorld* World = GetWorld();
	if (bShuttingDown || !CanUseLocalVFX(World) || UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)
		|| Record.Position.ContainsNaN() || Record.Direction.ContainsNaN() || !FMath::IsFinite(Record.ImpulseSpeed)
		|| Record.ImpulseSpeed <= UE_KINDA_SMALL_NUMBER || Record.ImpulseSpeed > MAX_flt) return false;

	const FVector Direction = Record.Direction.GetSafeNormal2D();
	if (Direction.IsNearlyZero()) return false;

	auto* Entry = FindListenerEntry(Channel);
	if (!Entry || !Entry->bHitVFXChannel || !IsValid(Entry->Component) || !Entry->Component->IsRegistered()
		|| Entry->Component->IsPaused()) return false;

	Entry->PendingHitVFX.Add({ Record.Position, Direction, Record.ImpulseSpeed });
	return true;
}

void UFluxPrimeCrowdsVFXSubsystem::DiscardPendingHitVFX(const UNiagaraDataChannelAsset* Channel)
{
	check(IsInGameThread());
	if (auto* Entry = FindListenerEntry(Channel)) Entry->PendingHitVFX.Reset();
}

void UFluxPrimeCrowdsVFXSubsystem::DiscardPendingDeathVFX(const UNiagaraDataChannelAsset* Channel)
{
	check(IsInGameThread());
	if (auto* Entry = FindListenerEntry(Channel)) Entry->PendingDeathPositions.Reset();
}

bool UFluxPrimeCrowdsVFXSubsystem::CanUseAbilityVFX() const
{
	const UWorld* World = GetWorld();
	if (bShuttingDown || !CanUseLocalVFX(World) || World->GetNetMode() == NM_Client) return false;
#if WITH_DEV_AUTOMATION_TESTS
	if (AbilityVFXTestWriter) return true;
#endif
	return FApp::CanEverRender();
}

uint64 UFluxPrimeCrowdsVFXSubsystem::PreWarmAbilityVFX(UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel,
	EFluxPrimeCrowdsAbilityVFX Kind, int32 MaxRecordsPerTick)
{
	check(IsInGameThread());
	if (!CanUseAbilityVFX() || (!System && !Channel)) return 0;
	FFluxPrimeCrowdsVFXListener* Entry = FindListenerEntry(Channel);
	if (Entry && (Entry->AbilityVFXKind != Kind || Entry->AbilitySystem != System))
	{
		UE_LOG(LogFluxPrime, Warning, TEXT("Crowd ability VFX channel %s is already bound to another event or system."), *GetPathNameSafe(Channel));
		return 0;
	}
	if (MaxRecordsPerTick <= 0 || !HasAbilityVFXSchema(System, Channel, Kind))
	{
		UE_LOG(LogFluxPrime, Warning, TEXT("Invalid crowd ability VFX schema, system, or capacity for %s."), *GetPathNameSafe(Channel));
		return 0;
	}
	// Initialize the channel handler before combat without publishing a seed record.
	Channel->Get()->GetLayoutInfo();
	if (!UNiagaraDataChannelLibrary::GetNiagaraDataChannel(GetWorld(), Channel)) return 0;

#if WITH_DEV_AUTOMATION_TESTS
	if (AbilityVFXTestWriter)
	{
		if (!Entry)
		{
			Entry = &Listeners.AddDefaulted_GetRef();
			Entry->Channel = Channel;
			Entry->AbilityVFXKind = Kind;
		}
	}
	else
#endif
	{
		if (!EnsureListener(System, Channel, AbilityPositionName, false, nullptr, Kind)) return 0;
		Entry = FindListenerEntry(Channel);
	}

	if (Entry->AbilityListenerId == 0)
	{
		Entry->AbilitySystem = System;
		Entry->AbilityListenerId = NextAbilityListenerId++;
		Entry->MaxAbilityRecordsPerTick = MaxRecordsPerTick;
	}
	else
	{
		// All fragments sharing a channel respect its tightest configured budget.
		Entry->MaxAbilityRecordsPerTick = FMath::Min(Entry->MaxAbilityRecordsPerTick, MaxRecordsPerTick);
	}
	return Entry->AbilityListenerId;
}

bool UFluxPrimeCrowdsVFXSubsystem::IsAbilityListenerReady(const FFluxPrimeCrowdsVFXListener& Entry) const
{
#if WITH_DEV_AUTOMATION_TESTS
	if (AbilityVFXTestWriter) return true;
#endif
	return IsValid(Entry.Component) && Entry.Component->IsRegistered() && !Entry.Component->IsPaused()
		&& !Entry.Component->IsComplete();
}

bool UFluxPrimeCrowdsVFXSubsystem::QueueAbilityVFX(uint64 ListenerId, EFluxPrimeCrowdsAbilityVFX Kind,
	const FFluxPrimeCrowdsAbilityVFXRecord& Record)
{
	check(IsInGameThread());
	if (ListenerId == 0 || !CanUseAbilityVFX() || UFluxPrimePauseWorldSubsystem::IsWorldPaused(GetWorld())
		|| Record.Position.ContainsNaN() || Record.Axis.ContainsNaN()) return false;

	const FVector Axis = Record.Axis.GetSafeNormal();
	if (Axis.IsNearlyZero()) return false;
	FFluxPrimeCrowdsVFXListener* Entry = Listeners.FindByPredicate([ListenerId](const FFluxPrimeCrowdsVFXListener& Listener)
	{
		return Listener.AbilityListenerId == ListenerId;
	});
	if (!Entry || Entry->AbilityVFXKind != Kind || !IsAbilityListenerReady(*Entry)
		|| Entry->PendingAbilityVFX.Num() >= Entry->MaxAbilityRecordsPerTick) return false;

	Entry->PendingAbilityVFX.Add({Record.Position, Axis, Record.HitType});
	return true;
}

void UFluxPrimeCrowdsVFXSubsystem::FlushAbilityVFX(UWorld* World, FFluxPrimeCrowdsVFXListener& Entry)
{
	const auto& Records = Entry.PendingAbilityVFX;
	if (Records.IsEmpty()) return;
	ON_SCOPE_EXIT { Entry.PendingAbilityVFX.Reset(); };
	if (!CanUseAbilityVFX() || UFluxPrimePauseWorldSubsystem::IsWorldPaused(World) || !IsAbilityListenerReady(Entry)
		|| !HasAbilityVFXSchema(Entry.AbilitySystem, Entry.Channel, Entry.AbilityVFXKind)) return;

#if WITH_DEV_AUTOMATION_TESTS
	if (AbilityVFXTestWriter && !AbilityVFXTestWriter(Entry.Channel, Records)) return;
#endif

	const bool bImpact = Entry.AbilityVFXKind == EFluxPrimeCrowdsAbilityVFX::ProjectileImpact;
	auto* Writer = UNiagaraDataChannelLibrary::WriteToNiagaraDataChannel(World, Entry.Channel,
		FNiagaraDataChannelSearchParameters(Records[0].Position), Records.Num(), false, true, false,
		bImpact ? TEXT("FluxPrime.ProjectileImpact") : TEXT("FluxPrime.MeleeExecution"));
	if (!Writer)
	{
		UE_LOG(LogFluxPrime, Verbose, TEXT("Crowd ability VFX write failed for %s. Dropped %d records."),
			*GetPathNameSafe(Entry.Channel.Get()), Records.Num());
		return;
	}

	for (int32 Index = 0; Index < Records.Num(); ++Index)
	{
		const auto& Record = Records[Index];
		Writer->WritePosition(AbilityPositionName, Index, Record.Position);
		Writer->WriteVector(bImpact ? ImpactNormalName : MeleeDirectionName, Index, Record.Axis);
		if (bImpact) Writer->WriteInt(ImpactHitTypeName, Index, static_cast<int32>(Record.HitType));
	}
	PublishCount += Records.Num();
}

void UFluxPrimeCrowdsVFXSubsystem::OnWorldTickStart(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	if (World != GetWorld() || (!World->bIsTearingDown && !UFluxPrimePauseWorldSubsystem::IsWorldPaused(World))) return;

	for (auto& Entry : Listeners)
	{
		Entry.PendingAbilityVFX.Reset();
		Entry.PendingHitVFX.Reset();
		Entry.PendingDeathPositions.Reset();
		DiscardSpawnBatch(Entry, World->bIsTearingDown ? TEXT("WorldTeardown") : TEXT("PausedTick"));
	}
}

void UFluxPrimeCrowdsVFXSubsystem::OnWorldPreActorTick(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	if (World != GetWorld() || bShuttingDown) return;

	for (auto& Entry : Listeners)
	{
		if (Entry.AbilityVFXKind != EFluxPrimeCrowdsAbilityVFX::None)
		{
			FlushAbilityVFX(World, Entry);
			continue;
		}
		if (Entry.bSpawnChannel)
		{
			FlushSpawnVFX(World, Entry);
			continue;
		}
		ON_SCOPE_EXIT
		{
			Entry.PendingHitVFX.Reset();
			Entry.PendingDeathPositions.Reset();
		};
		auto& Records = Entry.PendingHitVFX;
		if (Records.IsEmpty() && Entry.PendingDeathPositions.IsEmpty()) continue;

		if (!CanUseLocalVFX(World) || UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)
			|| !IsValid(Entry.Component) || !Entry.Component->IsRegistered() || Entry.Component->IsPaused()) continue;

		if (!Entry.PendingDeathPositions.IsEmpty() && !Entry.bHitVFXChannel
			&& IsConfigurationValid(Entry.Component->GetAsset(), Entry.Channel, Entry.PositionVariable))
		{
			WritePositions(Entry.Channel, Entry.PositionVariable, Entry.PendingDeathPositions, true, NotifyWriteSource);
		}
		if (Records.IsEmpty() || !HasHitVFXSchema(Entry.Channel)) continue;

		UNiagaraDataChannelWriter* Writer = nullptr;
#if WITH_DEV_AUTOMATION_TESTS
		++HitVFXWriteAttempts;
		if (!std::exchange(bFailNextHitVFXWrite, false))
#endif
		{
			// Niagara has begun the frame and actor tick groups have not run yet. The spawn reader is CPU-side.
			Writer = UNiagaraDataChannelLibrary::WriteToNiagaraDataChannel(
				World, Entry.Channel, FNiagaraDataChannelSearchParameters(Records[0].Position), Records.Num(),
				false, true, false, TEXT("FluxPrime.HitVFX"));
		}
		if (!Writer) continue;

		for (int32 Index = 0; Index < Records.Num(); ++Index)
		{
			const auto& Record = Records[Index];
			Writer->WritePosition(HitVFXPositionName, Index, Record.Position);
			Writer->WriteVector(HitVFXDirectionName, Index, Record.Direction);
			Writer->WriteFloat(HitVFXImpulseSpeedName, Index, Record.ImpulseSpeed);
			UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Hit VFX NDC %s: Position=%s Direction=%s ImpulseSpeed=%.6f cm/s"),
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
		DiscardSpawnBatch(Listener, bShuttingDown ? TEXT("Deinitialize") : TEXT("ShutdownListeners"));
		if (auto* Pause = GetWorld() ? GetWorld()->GetSubsystem<UFluxPrimePauseWorldSubsystem>() : nullptr)
			Pause->UnregisterNiagaraComponent(Listener.Component);
		if (IsValid(Listener.Component)) Listener.Component->DestroyComponent();
	}
	Listeners.Reset();
	SpawnLoggedReasons.Reset();
	SpawnLoggedListeners.Reset();
}

void UFluxPrimeCrowdsVFXSubsystem::Deinitialize()
{
	bShuttingDown = true;
	FWorldDelegates::OnWorldTickStart.RemoveAll(this);
	FWorldDelegates::OnWorldPreActorTick.RemoveAll(this);
	ShutdownListeners();
	Super::Deinitialize();
}
