#include "Data/FluxPrimeCrowdsDeathEventChannel.h"

#include "Engine/World.h"
#include "UObject/UObjectIterator.h"

namespace
{
	const UWorld* GetListenerWorld(const UObject& Listener)
	{
		const UWorld* World = Listener.GetWorld();
		return World ? World : Listener.GetTypedOuter<UWorld>();
	}
}

bool UFluxPrimeCrowdsDeathEventChannel::HasAnyListeners() const
{
	return OnEnemyDied.IsBound() || OnEnemyDiedNative.IsBound() || OnEnemyDeathsBatchNative.IsBound();
}

void UFluxPrimeCrowdsDeathEventChannel::BroadcastDeaths(const UWorld* SourceWorld,
	TConstArrayView<FFluxPrimeCrowdsDeathEvent> Events)
{
	if (Events.IsEmpty() || !IsValid(SourceWorld) || SourceWorld->bIsTearingDown
		|| SourceWorld->GetNetMode() == NM_Client) return;

	if (OnEnemyDeathsBatchNative.IsBound())
	{
		OnEnemyDeathsBatchNative.Broadcast(Events);
	}
	if (!OnEnemyDied.IsBound() && !OnEnemyDiedNative.IsBound()) return;

	for (const FFluxPrimeCrowdsDeathEvent& Event : Events)
	{
		if (SourceWorld->bIsTearingDown) break;
		if (OnEnemyDiedNative.IsBound())
		{
			OnEnemyDiedNative.Broadcast(Event);
		}
		if (SourceWorld->bIsTearingDown || !OnEnemyDied.IsBound()) continue;

		// Prune a copy so dispatch never changes the listeners of another PIE world.
		FOnFluxPrimeCrowdDeathEventBP WorldListeners = OnEnemyDied;
		for (const UObject* Target : WorldListeners.GetAllObjects())
		{
			const UWorld* TargetWorld = GetListenerWorld(*Target);
			if (TargetWorld && TargetWorld != SourceWorld)
			{
				WorldListeners.RemoveAll(Target);
			}
		}
		WorldListeners.Broadcast(Event);
	}
}

void UFluxPrimeCrowdsDeathEventChannel::PostInitProperties()
{
	Super::PostInitProperties();
	RegisterWorldCleanup();
}

void UFluxPrimeCrowdsDeathEventChannel::PostLoad()
{
	Super::PostLoad();
	RegisterWorldCleanup();
}

void UFluxPrimeCrowdsDeathEventChannel::RegisterWorldCleanup()
{
	if (IsInGameThread() && !IsTemplate() && !WorldCleanupHandle.IsValid())
	{
		WorldCleanupHandle = FWorldDelegates::OnWorldCleanup.AddUObject(this, &ThisClass::HandleWorldCleanup);
	}
}

void UFluxPrimeCrowdsDeathEventChannel::BeginDestroy()
{
	FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupHandle);
	WorldCleanupHandle.Reset();
	Super::BeginDestroy();
}

void UFluxPrimeCrowdsDeathEventChannel::HandleWorldCleanup(UWorld* World, bool, bool)
{
	for (const UObject* Target : OnEnemyDied.GetAllObjects())
	{
		if (GetListenerWorld(*Target) == World)
		{
			OnEnemyDied.RemoveAll(Target);
		}
	}
	if (!OnEnemyDiedNative.IsBound() && !OnEnemyDeathsBatchNative.IsBound()) return;

	// The public native multicast API supports object removal but has no target enumerator.
	for (TObjectIterator<UObject> It; It; ++It)
	{
		const UObject* Target = *It;
		if ((OnEnemyDiedNative.IsBoundToObject(Target) || OnEnemyDeathsBatchNative.IsBoundToObject(Target))
			&& GetListenerWorld(*Target) == World)
		{
			OnEnemyDiedNative.RemoveAll(Target);
			OnEnemyDeathsBatchNative.RemoveAll(Target);
		}
	}
}
