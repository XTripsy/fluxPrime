// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "FluxPrimeEditorTypes.generated.h"

class UObject;

/** Severity of one editor diagnostic. Errors block catalog registration. */
UENUM()
enum class EFluxPrimeDiagnosticSeverity : uint8
{
	Info,
	Warning,
	Error
};

/** Runtime role a diagnostic applies to. */
UENUM()
enum class EFluxPrimeValidationRole : uint8
{
	Any,
	Server,
	Client
};

/**
 * One read-only authoring diagnostic. Carries the asset, the field or fragment,
 * the role, and the correction so the Workbench can link to the source.
 */
USTRUCT(BlueprintType)
struct FLUXPRIMEEDITOR_API FFluxPrimeDiagnostic
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Diagnostic")
	EFluxPrimeDiagnosticSeverity Severity = EFluxPrimeDiagnosticSeverity::Warning;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Diagnostic")
	EFluxPrimeValidationRole Role = EFluxPrimeValidationRole::Any;

	/** Stable identifier, for example Context.DataModule.Missing. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Diagnostic")
	FName Code;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Diagnostic")
	FString Message;

	/** Property path or fragment that owns the problem. Empty for asset-wide findings. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Diagnostic")
	FString Field;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Diagnostic")
	TSoftObjectPtr<UObject> Asset;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Diagnostic")
	FString Correction;

	bool IsError() const { return Severity == EFluxPrimeDiagnosticSeverity::Error; }
	bool IsWarning() const { return Severity == EFluxPrimeDiagnosticSeverity::Warning; }
};

namespace FluxPrimeEditor
{
	/** Builds a diagnostic with the fields every caller must set. */
	FLUXPRIMEEDITOR_API FFluxPrimeDiagnostic MakeDiagnostic(
		EFluxPrimeDiagnosticSeverity Severity,
		FName Code,
		const FString& Message,
		EFluxPrimeValidationRole Role = EFluxPrimeValidationRole::Any,
		const UObject* Asset = nullptr,
		const FString& Field = FString(),
		const FString& Correction = FString());

	FLUXPRIMEEDITOR_API FString SeverityToString(EFluxPrimeDiagnosticSeverity Severity);
	FLUXPRIMEEDITOR_API FString RoleToString(EFluxPrimeValidationRole Role);
}
