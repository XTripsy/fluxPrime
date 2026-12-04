#pragma once

#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "FluxPrimeSessionTestIdentity.generated.h"

/** Concrete non-Crowds identity for session isolation tests. */
UCLASS()
class UFluxPrimeSessionTestIdentity : public UFluxPrimeBaseEntityConfiguration
{
	GENERATED_BODY()

public:
	bool bEmitValidationDiagnostic = false;

	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		EFluxPrimeValidationPass Pass, TArray<FFluxPrimeConfigDiagnostic>& Out) const override
	{
		Super::ValidateConfiguration(View, Pass, Out);
		if (bEmitValidationDiagnostic && Pass == EFluxPrimeValidationPass::CatalogEntry)
		{
			FluxPrimeCapabilities::AddDiagnostic(Out, EFluxPrimeConfigSeverity::Warning,
				TEXT("Test.Entity.Invariant"), TEXT("TestValue.Nested"), TEXT("Fixture invariant."),
				EFluxPrimeConfigRole::Client, this, TEXT("Fixture correction."));
		}
	}
};
