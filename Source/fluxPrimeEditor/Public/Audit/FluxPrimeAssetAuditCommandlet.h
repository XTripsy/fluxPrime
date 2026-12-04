// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "FluxPrimeAssetAuditCommandlet.generated.h"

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
class UFluxPrimeAssetAuditCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UFluxPrimeAssetAuditCommandlet();

	virtual int32 Main(const FString& Params) override;
};
