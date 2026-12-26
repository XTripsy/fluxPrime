// Fill out your copyright notice in the Description page of Project Settings.

#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"

#include "Engine/StaticMesh.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#include "UObject/UnrealType.h"
#endif

namespace
{
	const FName MeshSlot(TEXT("Mesh"));
	const FName StateSlot(TEXT("State"));
}

void UFluxPrimeBaseEntityConfiguration::GetConfigurationReferences(TArray<FFluxPrimeConfigReference>& Out) const
{
	FFluxPrimeConfigReference MeshReference;
	MeshReference.Slot = MeshSlot;
	MeshReference.Asset = Mesh.ToSoftObjectPath();
	MeshReference.ExpectedClass = UStaticMesh::StaticClass();
	MeshReference.bRequiredForRegistration = false;
	Out.Add(MoveTemp(MeshReference));

	FFluxPrimeConfigReference StateReference;
	StateReference.Slot = StateSlot;
	StateReference.Asset = StateIdentity ? FSoftObjectPath(StateIdentity.Get()) : FSoftObjectPath();
	StateReference.ExpectedClass = UFluxPrimeStateConfiguration::StaticClass();
	StateReference.bRequiredForRegistration = true;
	Out.Add(MoveTemp(StateReference));
}

bool UFluxPrimeBaseEntityConfiguration::SetConfigurationReference(const FName Slot, UObject* Asset,
	FString& OutError)
{
	if (Slot == MeshSlot)
	{
		if (Asset && !Asset->IsA<UStaticMesh>())
		{
			OutError = TEXT("The Mesh slot expects a UStaticMesh.");
			return false;
		}
		Mesh = TSoftObjectPtr<UStaticMesh>(Cast<UStaticMesh>(Asset));
		return true;
	}

	if (Slot == StateSlot)
	{
		if (Asset && !Asset->IsA<UFluxPrimeStateConfiguration>())
		{
			OutError = TEXT("The State slot expects a UFluxPrimeStateConfiguration.");
			return false;
		}
		StateIdentity = Cast<UFluxPrimeStateConfiguration>(Asset);
		return true;
	}

	OutError = FString::Printf(TEXT("Unsupported configuration reference slot '%s'."), *Slot.ToString());
	return false;
}

void UFluxPrimeBaseEntityConfiguration::GetGlobalTags(FFluxPrimeGlobalTagSnapshot& Out) const
{
	if (!StateIdentity)
	{
		return;
	}

	for (int32 Index = 0; Index < StateIdentity->StateData.Num(); ++Index)
	{
		const FFluxPrimeStateDataEditor& State = StateIdentity->StateData[Index];
		FluxPrimeCapabilities::AddStateTag(Out, State.IdentityState,
			FString::Printf(TEXT("StateData[%d].IdentityState"), Index));
	}
}

void UFluxPrimeBaseEntityConfiguration::ValidateConfiguration(const FFluxPrimeConfigurationView& View,
	const EFluxPrimeValidationPass Pass, TArray<FFluxPrimeConfigDiagnostic>& Out) const
{
	// Shared field validation is added when the editor validation service moves
	// behind this contract; the default intentionally reports nothing.
}

void UFluxPrimeBaseEntityConfiguration::GetConfigurationFacts(FFluxPrimeEntityFacts& Out) const
{
}

TArray<FFluxPrimeBPConfigReference> UFluxPrimeBaseEntityConfiguration::GetConfigurationReferencesBP() const
{
	TArray<FFluxPrimeConfigReference> References;
	GetConfigurationReferences(References);

	TArray<FFluxPrimeBPConfigReference> Result;
	Result.Reserve(References.Num());
	for (const FFluxPrimeConfigReference& Reference : References)
	{
		Result.Add(FluxPrimeBlueprintCapabilities::ToBPReference(Reference));
	}
	return Result;
}

bool UFluxPrimeBaseEntityConfiguration::SetConfigurationReferenceBP(const FName Slot, UObject* Asset,
	FString& OutError)
{
	OutError.Reset();

#if WITH_EDITOR
	// Capture pre-change state for any active undo transaction without dirtying the package on failure.
	Modify(false);
#endif

	const bool bSuccess = SetConfigurationReference(Slot, Asset, OutError);

#if WITH_EDITOR
	if (bSuccess)
	{
		MarkPackageDirty();
	}
#endif

	return bSuccess;
}

FFluxPrimeBPGlobalTagSnapshot UFluxPrimeBaseEntityConfiguration::GetGlobalTagsBP() const
{
	FFluxPrimeGlobalTagSnapshot Snapshot;
	GetGlobalTags(Snapshot);
	return FluxPrimeBlueprintCapabilities::ToBPGlobalTagSnapshot(Snapshot);
}

bool UFluxPrimeBaseEntityConfiguration::ValidateConfigurationBP(const FFluxPrimeBPConfigurationView& View,
	const EFluxPrimeBPValidationPass Pass, TArray<FFluxPrimeBPConfigDiagnostic>& OutDiagnostics) const
{
	OutDiagnostics.Reset();

	FFluxPrimeConfigurationView NativeView;
	NativeView.ManagerConfiguration = View.ManagerConfiguration.Get();
	NativeView.SystemsConfiguration = View.SystemsConfiguration.Get();
	NativeView.DataStoreConfiguration = View.DataStoreConfiguration.Get();
	NativeView.EntityCatalog = View.EntityCatalog.Get();
	NativeView.DebugConfiguration = View.DebugConfiguration.Get();
	NativeView.Domain = View.Domain;
	NativeView.Role = FluxPrimeBlueprintCapabilities::FromBPRole(View.Role);
	NativeView.GlobalTags = FluxPrimeBlueprintCapabilities::FromBPGlobalTagSnapshot(View.GlobalTags);

	FFluxPrimeCatalogCandidate NativeCandidate;
	if (View.bHasCandidate)
	{
		NativeCandidate.Identity = View.Candidate.Identity.Get();
		NativeCandidate.Ordinal = View.Candidate.Ordinal;
		NativeCandidate.PoolCapacity = View.Candidate.PoolCapacity;
		NativeCandidate.SourceCatalog = View.Candidate.SourceCatalog;
		NativeCandidate.IdentityOwner = View.Candidate.IdentityOwner;
		NativeCandidate.FieldPrefix = View.Candidate.FieldPrefix;
		NativeView.Candidate = &NativeCandidate;
	}

	TArray<FFluxPrimeConfigDiagnostic> NativeDiagnostics;
	ValidateConfiguration(NativeView, FluxPrimeBlueprintCapabilities::FromBPValidationPass(Pass), NativeDiagnostics);

	bool bIsValid = true;
	OutDiagnostics.Reserve(NativeDiagnostics.Num());
	for (const FFluxPrimeConfigDiagnostic& Diagnostic : NativeDiagnostics)
	{
		if (Diagnostic.Severity == EFluxPrimeConfigSeverity::Error)
		{
			bIsValid = false;
		}
		OutDiagnostics.Add(FluxPrimeBlueprintCapabilities::ToBPDiagnostic(Diagnostic));
	}

	return bIsValid;
}

FFluxPrimeBPEntityFacts UFluxPrimeBaseEntityConfiguration::GetConfigurationFactsBP() const
{
	FFluxPrimeEntityFacts Facts;
	GetConfigurationFacts(Facts);
	return FluxPrimeBlueprintCapabilities::ToBPEntityFacts(Facts);
}

#if WITH_EDITOR
void UFluxPrimeBaseEntityConfiguration::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = PropertyChangedEvent.GetPropertyName();
	const FName MemberPropertyName = PropertyChangedEvent.GetMemberPropertyName();
	const FName SizePropName = GET_MEMBER_NAME_CHECKED(UFluxPrimeBaseEntityConfiguration, Size);
	if (PropertyName == SizePropName || MemberPropertyName == SizePropName)
	{
		Size.Normalize(1, static_cast<int32>(TNumericLimits<int16>::Max()));
	}
}

EDataValidationResult UFluxPrimeBaseEntityConfiguration::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	constexpr int32 MinSize = 1;
	constexpr int32 MaxSize = static_cast<int32>(TNumericLimits<int16>::Max());

	if (Size.Min > Size.Max)
	{
		Context.AddError(FText::FromString(FString::Printf(
			TEXT("Size range is inverted (Min=%d > Max=%d); Min must be <= Max."),
			Size.Min, Size.Max)));
		Result = EDataValidationResult::Invalid;
	}
	if (Size.Min < MinSize || Size.Max > MaxSize)
	{
		Context.AddError(FText::FromString(FString::Printf(
			TEXT("Size range [%d..%d] is outside valid int16 carrier limits [%d..%d]."),
			Size.Min, Size.Max, MinSize, MaxSize)));
		Result = EDataValidationResult::Invalid;
	}

	return Result;
}
#endif
