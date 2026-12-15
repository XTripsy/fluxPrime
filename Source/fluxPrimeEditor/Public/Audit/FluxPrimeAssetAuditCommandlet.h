// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Commandlets/Commandlet.h"
#include "FluxPrimeAssetAuditCommandlet.generated.h"

/** Lightweight plugin descriptor summary used for dynamic redirect-module discovery. */
struct FLUXPRIMEEDITOR_API FFluxPrimeAuditPluginInfo
{
	FString PluginName;
	TArray<FString> ModuleNames;
	TArray<FString> EnabledPluginDependencies;
};

/**
 * Read-only asset audit used to prove a module/redirect migration before any
 * package is resaved. It never saves, deletes, or modifies packages.
 *
 * Usage:
 *   -run=FluxPrimeAssetAudit -Mode=Inventory -Output=<dir>
 *   -run=FluxPrimeAssetAudit -Mode=Snapshot -Output=<dir> [-Roots=/Game,/fluxPrime]
 *   -run=FluxPrimeAssetAudit -Mode=Redirects -Output=<dir> [-Config=<ini>]
 */
UCLASS()
class FLUXPRIMEEDITOR_API UFluxPrimeAssetAuditCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UFluxPrimeAssetAuditCommandlet();

	virtual int32 Main(const FString& Params) override;

	/** Resolves all module names owned by RootPluginName and any enabled plugin depending on it. */
	static TSet<FString> DiscoverPluginModules(const FString& RootPluginName = TEXT("fluxPrime"));

	/** Pure descriptor-graph resolver behind DiscoverPluginModules (enables deterministic headless testing). */
	static TSet<FString> CollectPluginModulesFromInfo(
		TConstArrayView<FFluxPrimeAuditPluginInfo> Plugins,
		const FString& RootPluginName = TEXT("fluxPrime"));

	/** Runs the redirect audit against ConfigPath and writes redirects.json into OutputDirectory. */
	static int32 AuditRedirectsFile(const FString& OutputDirectory, const FString& ConfigPath);
};
