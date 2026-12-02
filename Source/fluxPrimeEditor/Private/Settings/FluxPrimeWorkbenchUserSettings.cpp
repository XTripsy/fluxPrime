#include "Settings/FluxPrimeWorkbenchUserSettings.h"

FString UFluxPrimeWorkbenchUserSettings::MakeNodePositionKey(const UObject* Asset, const FGameplayTag& StateTag)
{
	if (!Asset) return FString();
	return FString::Printf(TEXT("%s|%s"), *Asset->GetPathName(), *StateTag.ToString());
}

void UFluxPrimeWorkbenchUserSettings::SetStateNodePosition(const FString& Key, const FVector2D& Position)
{
	if (Key.IsEmpty()) return;
	StateNodePositions.Add(Key, Position);
}

const FVector2D* UFluxPrimeWorkbenchUserSettings::FindStateNodePosition(const FString& Key) const
{
	return StateNodePositions.Find(Key);
}

void UFluxPrimeWorkbenchUserSettings::ClearStateNodePositions(const FString& AssetPath)
{
	if (AssetPath.IsEmpty()) return;

	const FString Prefix = AssetPath + TEXT("|");
	for (auto It = StateNodePositions.CreateIterator(); It; ++It)
	{
		if (It.Key().StartsWith(Prefix, ESearchCase::CaseSensitive)) It.RemoveCurrent();
	}
}
