#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "GameplayTagContainer.h"
#include "FluxPrimeWorkbenchUserSettings.generated.h"

/**
 * Per developer, per project Workbench state.
 *
 * Kept out of UFluxPrimeEditorSettings on purpose: that class holds shared authoring profiles in
 * Config/DefaultEditor.ini. A layout lock and canvas positions are personal, so they live in the
 * EditorPerProjectUserSettings config, never in a .uasset and never in project config.
 */
UCLASS(Config = EditorPerProjectUserSettings, DefaultConfig, meta = (DisplayName = "FluxPrime Workbench"))
class FLUXPRIMEEDITOR_API UFluxPrimeWorkbenchUserSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Frozen docking structure. Splitters stay live either way; only undocking and closing are blocked. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout")
	bool bIsLayoutLocked = false;

	/** Serialized dock layout as JSON (binary tree of splits and leaf wells with panel stacks). */
	UPROPERTY(Config)
	FString DockLayoutJson;

	/** Canvas position per "<AssetPath>|<StateTag>". Runtime state data never stores coordinates. */
	UPROPERTY(Config)
	TMap<FString, FVector2D> StateNodePositions;

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/** Stable key for a state node in one asset. */
	static FString MakeNodePositionKey(const UObject* Asset, const FGameplayTag& StateTag);

	void SetStateNodePosition(const FString& Key, const FVector2D& Position);

	/** Null when the asset has no stored canvas position for that state. */
	const FVector2D* FindStateNodePosition(const FString& Key) const;

	/** Drops every stored position belonging to one asset. */
	void ClearStateNodePositions(const FString& AssetPath);
};
