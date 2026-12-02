// Copyright Epic Games, Inc. All Rights Reserved.

#include "Types/FluxPrimeEditorTypes.h"

namespace FluxPrimeEditor
{
	FFluxPrimeDiagnostic MakeDiagnostic(
		const EFluxPrimeDiagnosticSeverity Severity,
		const FName Code,
		const FString& Message,
		const EFluxPrimeValidationRole Role,
		const UObject* Asset,
		const FString& Field,
		const FString& Correction)
	{
		FFluxPrimeDiagnostic Diagnostic;
		Diagnostic.Severity = Severity;
		Diagnostic.Code = Code;
		Diagnostic.Message = Message;
		Diagnostic.Role = Role;
		Diagnostic.Field = Field;
		Diagnostic.Correction = Correction;
		if (Asset)
		{
			Diagnostic.Asset = const_cast<UObject*>(Asset);
		}
		return Diagnostic;
	}

	FString SeverityToString(const EFluxPrimeDiagnosticSeverity Severity)
	{
		switch (Severity)
		{
		case EFluxPrimeDiagnosticSeverity::Info: return TEXT("Info");
		case EFluxPrimeDiagnosticSeverity::Warning: return TEXT("Warning");
		case EFluxPrimeDiagnosticSeverity::Error: return TEXT("Error");
		default: return TEXT("Unknown");
		}
	}

	FString RoleToString(const EFluxPrimeValidationRole Role)
	{
		switch (Role)
		{
		case EFluxPrimeValidationRole::Server: return TEXT("Server");
		case EFluxPrimeValidationRole::Client: return TEXT("Client");
		default: return TEXT("Any");
		}
	}
}
