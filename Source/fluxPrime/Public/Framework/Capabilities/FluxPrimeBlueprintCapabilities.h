// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/SoftObjectPath.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "FluxPrimeBlueprintCapabilities.generated.h"

class UFluxPrimeBaseEntityConfiguration;
class UFluxPrimeDebugConfiguration;
class UFluxPrimeEntityCatalogConfiguration;
class UFluxPrimeModuleConfiguration;
class UFluxPrimeSystemsConfiguration;

UENUM(BlueprintType)
enum class EFluxPrimeBPConfigRole : uint8
{
	Any,
	Server,
	Client
};

UENUM(BlueprintType)
enum class EFluxPrimeBPConfigSeverity : uint8
{
	Info,
	Warning,
	Error
};

UENUM(BlueprintType)
enum class EFluxPrimeBPValidationPass : uint8
{
	Configuration,
	Role,
	Draft,
	CatalogEntry
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBPConfigReference
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FName Slot = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FSoftObjectPath Asset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FSoftClassPath ExpectedClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	bool bRequiredForRegistration = false;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBPGlobalTagSnapshot
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TArray<FGameplayTag> StateTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TArray<FGameplayTag> NotifyTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TMap<FGameplayTag, int32> StateTagIds;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TArray<FGameplayTag> DuplicateStateTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TArray<FGameplayTag> DuplicateNotifyTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TArray<FString> InvalidTagFields;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBPTagFact
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FGameplayTag Tag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FString Owner;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FString Field;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	EFluxPrimeBPConfigRole Role = EFluxPrimeBPConfigRole::Any;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBPCapabilityFact
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FName Capability = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FString Owner;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FString Field;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	EFluxPrimeBPConfigRole Role = EFluxPrimeBPConfigRole::Any;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBPEntityFacts
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TArray<FFluxPrimeBPTagFact> RequestedAbilityTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TArray<FFluxPrimeBPCapabilityFact> RequiredCapabilities;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBPConfigDiagnostic
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	EFluxPrimeBPConfigSeverity Severity = EFluxPrimeBPConfigSeverity::Info;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	EFluxPrimeBPConfigRole Role = EFluxPrimeBPConfigRole::Any;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FName Code = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FSoftObjectPath Asset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FString Field;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FString Message;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FString Correction;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBPCatalogCandidate
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TObjectPtr<UFluxPrimeBaseEntityConfiguration> Identity = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	int32 Ordinal = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	int32 PoolCapacity = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FSoftObjectPath SourceCatalog;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FSoftObjectPath IdentityOwner;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FString FieldPrefix;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBPConfigurationView
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TObjectPtr<UFluxPrimeModuleConfiguration> ManagerConfiguration = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TObjectPtr<UFluxPrimeSystemsConfiguration> SystemsConfiguration = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TObjectPtr<UFluxPrimeDataStoreConfiguration> DataStoreConfiguration = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TObjectPtr<UFluxPrimeEntityCatalogConfiguration> EntityCatalog = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	TObjectPtr<UFluxPrimeDebugConfiguration> DebugConfiguration = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FName Domain = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	EFluxPrimeBPConfigRole Role = EFluxPrimeBPConfigRole::Any;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	FFluxPrimeBPGlobalTagSnapshot GlobalTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration")
	bool bHasCandidate = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FluxPrime|Configuration", meta = (EditCondition = "bHasCandidate"))
	FFluxPrimeBPCatalogCandidate Candidate;
};

namespace FluxPrimeBlueprintCapabilities
{
	FLUXPRIME_API EFluxPrimeBPConfigRole ToBPRole(EFluxPrimeConfigRole Role);
	FLUXPRIME_API EFluxPrimeConfigRole FromBPRole(EFluxPrimeBPConfigRole Role);

	FLUXPRIME_API EFluxPrimeBPConfigSeverity ToBPSeverity(EFluxPrimeConfigSeverity Severity);
	FLUXPRIME_API EFluxPrimeValidationPass FromBPValidationPass(EFluxPrimeBPValidationPass Pass);

	FLUXPRIME_API FFluxPrimeBPConfigReference ToBPReference(const FFluxPrimeConfigReference& Source);
	FLUXPRIME_API FFluxPrimeBPGlobalTagSnapshot ToBPGlobalTagSnapshot(const FFluxPrimeGlobalTagSnapshot& Source);
	FLUXPRIME_API FFluxPrimeGlobalTagSnapshot FromBPGlobalTagSnapshot(const FFluxPrimeBPGlobalTagSnapshot& Source);
	FLUXPRIME_API FFluxPrimeBPEntityFacts ToBPEntityFacts(const FFluxPrimeEntityFacts& Source);
	FLUXPRIME_API FFluxPrimeBPConfigDiagnostic ToBPDiagnostic(const FFluxPrimeConfigDiagnostic& Source);
}
