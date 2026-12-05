#include "Workbench/FluxPrimeOrderingService.h"

#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Editor.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Algo/StableSort.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "UObject/UnrealType.h"
#include "ScopedTransaction.h"

namespace
{
	FString SnapshotProperty(const UObject* Asset, const FName PropertyName)
	{
		const FProperty* Property = FindFProperty<FProperty>(Asset->GetClass(), PropertyName);
		check(Property);
		FString Value;
		// Reflection exports instanced struct values and reference paths, not allocation headers or caches.
		Property->ExportTextItem_Direct(Value, Property->ContainerPtrToValuePtr<void>(Asset),
			nullptr, nullptr, PPF_None);
		return Value;
	}

	bool IsPIE()
	{
		return GEditor && GEditor->PlayWorld;
	}

	/**
	 * In-memory packages (no rooted path) are authoring drafts and stay writable.
	 * On-disk targets must be project content and not read-only.
	 */
	bool IsWritableTarget(const UObject* Object, FString& OutError)
	{
		const UPackage* Package = Object ? Object->GetOutermost() : nullptr;
		if (!Package)
		{
			OutError = TEXT("The ordering target is unavailable.");
			return false;
		}
		if (Package == GetTransientPackage()) return true;
		const FString Name = Package->GetName();
		if (!Name.StartsWith(TEXT("/")) || Name.StartsWith(TEXT("/Temp/"))) return true;
		if (!Name.StartsWith(TEXT("/Game/")))
		{
			OutError = FString::Printf(TEXT("%s is not project content; copy it into /Game before reordering."), *Name);
			return false;
		}
		const FString Filename = FPackageName::LongPackageNameToFilename(Name, FPackageName::GetAssetPackageExtension());
		if (IFileManager::Get().IsReadOnly(*Filename))
		{
			OutError = FString::Printf(TEXT("%s is read-only; check it out before reordering."), *Name);
			return false;
		}
		return true;
	}

	/** Keeps only diagnostics the baseline did not already report, so previews show new effects. */
	FFluxPrimeValidationReport FilterNew(const FFluxPrimeValidationReport& Baseline,
		const FFluxPrimeValidationReport& Candidate, const UObject* SourceAsset,
		const UObject* CandidateAsset, const TArray<int32>& Order, const FString& ArrayName)
	{
		FFluxPrimeValidationReport Result;
		Result.ProfileName = Candidate.ProfileName;
		Result.Role = Candidate.Role;
		TArray<FFluxPrimeDiagnostic> Remaining = Baseline.Diagnostics;
		for (FFluxPrimeDiagnostic Diagnostic : Candidate.Diagnostics)
		{
			const bool bCandidateOwner = Diagnostic.Asset.ToSoftObjectPath() == FSoftObjectPath(CandidateAsset);
			if (bCandidateOwner)
			{
				Diagnostic.Asset = const_cast<UObject*>(SourceAsset);
			}
			FString OriginalField = Diagnostic.Field;
			for (int32 Index = 0; Index < Order.Num(); ++Index)
			{
				const FString Prefix = FString::Printf(TEXT("%s[%d]"), *ArrayName, Index);
				if (OriginalField.StartsWith(Prefix) && (bCandidateOwner || ArrayName == TEXT("ArchetypeEntityCatalog")))
				{
					OriginalField = FString::Printf(TEXT("%s[%d]"), *ArrayName, Order[Index]) + OriginalField.Mid(Prefix.Len());
					break;
				}
			}
			// Consume matches once: one old finding must not hide several new findings.
			const int32 Match = Remaining.IndexOfByPredicate([&](const FFluxPrimeDiagnostic& Existing)
			{
				return Existing.Severity == Diagnostic.Severity && Existing.Role == Diagnostic.Role &&
					Existing.Code == Diagnostic.Code && Existing.Field == OriginalField &&
					Existing.Asset.ToSoftObjectPath() == Diagnostic.Asset.ToSoftObjectPath();
			});
			if (Match == INDEX_NONE) Result.Diagnostics.Add(Diagnostic);
			else Remaining.RemoveAt(Match);
		}
		return Result;
	}

	/** Rejects orders that are not permutations of 0..Num-1. */
	bool IsValidPermutation(const TArray<int32>& Order, int32 Num)
	{
		if (Order.Num() != Num) return false;
		TArray<bool> Seen;
		Seen.Init(false, Num);
		for (const int32 Index : Order)
		{
			if (!Seen.IsValidIndex(Index) || Seen[Index]) return false;
			Seen[Index] = true;
		}
		return true;
	}

	template <typename TArrayType>
	void Permute(TArrayType& Array, const TArray<int32>& Order)
	{
		TArrayType Reordered;
		Reordered.Reserve(Array.Num());
		for (const int32 Index : Order) Reordered.Add(MoveTemp(Array[Index]));
		Array = MoveTemp(Reordered);
	}
}

FFluxPrimeOrderPreview FFluxPrimeOrderingService::PreviewSystemOrder(const FFluxPrimeResolvedProfile& Context)
{
	FFluxPrimeOrderPreview Preview;
	if (!Context.SystemsConfiguration)
	{
		Preview.Error = TEXT("Resolve a profile with a systems configuration first.");
		return Preview;
	}

	const TArray<FInstancedStruct>& Systems = Context.SystemsConfiguration->SystemFragments;
	Preview.SourceAsset = Context.SystemsConfiguration;
	Preview.Signature = SnapshotProperty(Context.SystemsConfiguration, TEXT("SystemFragments"));
	if (Systems.IsEmpty())
	{
		Preview.Error = TEXT("The systems configuration has no fragments.");
		return Preview;
	}

	TArray<int32> Indices;
	Indices.Reserve(Systems.Num());
	for (int32 Index = 0; Index < Systems.Num(); ++Index) Indices.Add(Index);

	// Stable sort by constraint class: prerequisites, snapshots, neutral, interpolation, render.
	auto Key = [&Systems](int32 Index)
	{
		const FInstancedStruct& Fragment = Systems[Index];
		const FFluxPrimeBaseSystem* Base = Fragment.GetPtr<FFluxPrimeBaseSystem>();
		if (!Base) return 5;
		switch (Base->GetOrderClass())
		{
		case EFluxPrimeOrderClass::Prerequisite: return 0;
		case EFluxPrimeOrderClass::Snapshot: return 1;
		case EFluxPrimeOrderClass::Interpolation: return 3;
		case EFluxPrimeOrderClass::Render: return 4;
		default: return 2;
		}
	};
	Algo::StableSortBy(Indices, [&Key](const int32 Index) { return Key(Index); });

	Preview.Order = Indices;
	for (const int32 Index : Indices)
	{
		const UScriptStruct* Struct = Systems[Index].GetScriptStruct();
		Preview.Labels.Add(Struct ? Struct->GetName() : TEXT("null"));
		if (Key(Index) == 5)
		{
			Preview.Error = FString::Printf(
				TEXT("SystemFragments[%d] is not a FluxPrime system fragment; remove or replace it before sorting."),
				Index);
			return Preview;
		}
	}

	// Reuse the validation service on a transient candidate so Workbench and Data Validation agree.
	UFluxPrimeSystemsConfiguration* Candidate = DuplicateObject<UFluxPrimeSystemsConfiguration>(Context.SystemsConfiguration, GetTransientPackage());
	Permute(Candidate->SystemFragments, Preview.Order);
	FFluxPrimeResolvedProfile CandidateContext = Context;
	CandidateContext.SystemsConfiguration = Candidate;

	const FFluxPrimeValidationReport BaselineServer =
		FFluxPrimeValidationService::ValidateRole(Context, EFluxPrimeValidationRole::Server);
	const FFluxPrimeValidationReport BaselineClient =
		FFluxPrimeValidationService::ValidateRole(Context, EFluxPrimeValidationRole::Client);
	Preview.Server = FilterNew(BaselineServer,
		FFluxPrimeValidationService::ValidateRole(CandidateContext, EFluxPrimeValidationRole::Server),
		Context.SystemsConfiguration, Candidate, Preview.Order, TEXT("SystemFragments"));
	Preview.Client = FilterNew(BaselineClient,
		FFluxPrimeValidationService::ValidateRole(CandidateContext, EFluxPrimeValidationRole::Client),
		Context.SystemsConfiguration, Candidate, Preview.Order, TEXT("SystemFragments"));

	if (Preview.Server.HasErrors() || Preview.Client.HasErrors())
	{
		Preview.Error = TEXT("The proposed order introduces validation errors for the server or client role.");
		return Preview;
	}

	Preview.bSucceeded = true;
	return Preview;
}

bool FFluxPrimeOrderingService::ApplySystemOrder(const FFluxPrimeResolvedProfile& Context,
	const FFluxPrimeOrderPreview& Preview, FString& OutError)
{
	if (IsPIE())
	{
		OutError = TEXT("Stop PIE before changing system order.");
		return false;
	}
	UFluxPrimeSystemsConfiguration* Systems = Context.SystemsConfiguration;
	if (!Systems || !Preview.bSucceeded || !IsValidPermutation(Preview.Order, Systems->SystemFragments.Num()))
	{
		OutError = TEXT("The preview is not applicable to this systems configuration.");
		return false;
	}
	if (!IsWritableTarget(Systems, OutError)) return false;
	if (Preview.SourceAsset.Get() != Systems || SnapshotProperty(Systems, TEXT("SystemFragments")) != Preview.Signature)
	{
		OutError = TEXT("The systems configuration changed after the preview. Preview again before applying.");
		return false;
	}
	const FFluxPrimeOrderPreview Current = PreviewSystemOrder(Context);
	if (!Current.bSucceeded || Current.Order != Preview.Order)
	{
		OutError = TEXT("The ordering rules no longer pass for the current preview. Preview again before applying.");
		return false;
	}

	const FScopedTransaction Transaction(NSLOCTEXT("FluxPrime", "AutoSortSystems", "Auto-sort systems"));
	Systems->SetFlags(RF_Transactional);
	Systems->Modify();
	Permute(Systems->SystemFragments, Preview.Order);
	Systems->PostEditChange();
	Systems->MarkPackageDirty();
	return true;
}

FFluxPrimeOrderPreview FFluxPrimeOrderingService::PreviewCatalogReorder(const FFluxPrimeResolvedProfile& Context,
	const int32 FromIndex, const int32 ToIndex)
{
	FFluxPrimeOrderPreview Preview;
	const UFluxPrimeEntityCatalogConfiguration* Catalog = Context.EntityCatalog;
	if (!Catalog || !Catalog->ArchetypeEntityCatalog.IsValidIndex(FromIndex) ||
		!Catalog->ArchetypeEntityCatalog.IsValidIndex(ToIndex))
	{
		Preview.Error = TEXT("Choose two catalog entries to reorder.");
		return Preview;
	}
	if (FromIndex == ToIndex)
	{
		Preview.Error = TEXT("The entry already has that ordinal.");
		return Preview;
	}

	Preview.SourceAsset = Context.EntityCatalog;
	Preview.Signature = SnapshotProperty(Catalog, TEXT("ArchetypeEntityCatalog"));
	const int32 Num = Catalog->ArchetypeEntityCatalog.Num();
	for (int32 Index = 0; Index < Num; ++Index) Preview.Order.Add(Index);
	// Remove the entry from its old ordinal and insert it at the new one.
	Preview.Order.RemoveAt(FromIndex);
	Preview.Order.Insert(FromIndex, ToIndex);

	for (int32 Index = 0; Index < Num; ++Index)
	{
		const FFluxPrimeArchetypeEntityCatalog& Entry = Catalog->ArchetypeEntityCatalog[Preview.Order[Index]];
		Preview.Labels.Add(FString::Printf(TEXT("%d -> %d: %s"), Index, Preview.Order[Index],
			*GetNameSafe(Entry.EntityIdentity)));
	}

	UFluxPrimeEntityCatalogConfiguration* Candidate = DuplicateObject<UFluxPrimeEntityCatalogConfiguration>(Catalog, GetTransientPackage());
	Permute(Candidate->ArchetypeEntityCatalog, Preview.Order);
	const FFluxPrimeValidationReport Baseline = FFluxPrimeValidationService::ValidateCandidateCatalog(Context, Catalog);
	Preview.Server = FilterNew(Baseline, FFluxPrimeValidationService::ValidateCandidateCatalog(Context, Candidate),
		Catalog, Candidate, Preview.Order, TEXT("ArchetypeEntityCatalog"));
	if (Preview.Server.HasErrors())
	{
		Preview.Error = Preview.Server.ToSummary();
		return Preview;
	}

	Preview.bSucceeded = true;
	return Preview;
}

bool FFluxPrimeOrderingService::ApplyCatalogReorder(const FFluxPrimeResolvedProfile& Context,
	const FFluxPrimeOrderPreview& Preview, FString& OutError)
{
	if (IsPIE())
	{
		OutError = TEXT("Stop PIE before reordering the catalog.");
		return false;
	}
	UFluxPrimeEntityCatalogConfiguration* Catalog = Context.EntityCatalog;
	if (!Catalog || !Preview.bSucceeded || !IsValidPermutation(Preview.Order, Catalog->ArchetypeEntityCatalog.Num()))
	{
		OutError = TEXT("The preview is not applicable to this catalog.");
		return false;
	}
	if (!IsWritableTarget(Catalog, OutError)) return false;
	if (Preview.SourceAsset.Get() != Catalog || SnapshotProperty(Catalog, TEXT("ArchetypeEntityCatalog")) != Preview.Signature)
	{
		OutError = TEXT("The catalog changed after the preview. Preview again before applying.");
		return false;
	}

	UFluxPrimeEntityCatalogConfiguration* Candidate = DuplicateObject<UFluxPrimeEntityCatalogConfiguration>(Catalog, GetTransientPackage());
	Permute(Candidate->ArchetypeEntityCatalog, Preview.Order);
	const auto NewDiagnostics = FilterNew(
		FFluxPrimeValidationService::ValidateCandidateCatalog(Context, Catalog),
		FFluxPrimeValidationService::ValidateCandidateCatalog(Context, Candidate),
		Catalog, Candidate, Preview.Order, TEXT("ArchetypeEntityCatalog"));
	if (NewDiagnostics.HasErrors())
	{
		OutError = NewDiagnostics.ToSummary();
		return false;
	}

	const FScopedTransaction Transaction(NSLOCTEXT("FluxPrime", "ReorderCatalog", "Reorder catalog"));
	Catalog->SetFlags(RF_Transactional);
	Catalog->Modify();
	Permute(Catalog->ArchetypeEntityCatalog, Preview.Order);
	Catalog->PostEditChange();
	Catalog->MarkPackageDirty();
	return true;
}

bool FFluxPrimeOrderingService::MoveTransition(UFluxPrimeStateConfiguration* StateIdentity, const int32 StateIndex,
	const int32 TransitionIndex, const int32 Offset, FString& OutError)
{
	if (IsPIE())
	{
		OutError = TEXT("Stop PIE before changing transition order.");
		return false;
	}
	if (!StateIdentity || !StateIdentity->StateData.IsValidIndex(StateIndex))
	{
		OutError = TEXT("Select a state entry first.");
		return false;
	}
	if (Offset == 0 || FMath::Abs(Offset) != 1)
	{
		OutError = TEXT("Move a transition one position at a time.");
		return false;
	}

	FFluxPrimeStateDataEditor& StateData = StateIdentity->StateData[StateIndex];
	FFluxPrimeBaseStateTransition* Transition = StateData.Transition.GetMutablePtr<FFluxPrimeBaseStateTransition>();
	if (!Transition)
	{
		OutError = TEXT("This state entry does not use a registered transition wrapper.");
		return false;
	}
	const TArray<FFluxPrimeTransitionFragment>& Fragments = Transition->GetTransitionFragments();
	if (!Fragments.IsValidIndex(TransitionIndex) || !Fragments.IsValidIndex(TransitionIndex + Offset))
	{
		OutError = TEXT("There is no transition to move in that direction.");
		return false;
	}

	// Domain policy decides whether these fragments may move at all.
	const FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();
	const FFluxPrimeRegisteredTransitionWrapperType* Registration =
		Registry.FindTransitionWrapper(StateData.Transition.GetScriptStruct());
	const FFluxPrimeDomainDescriptor* Descriptor = Registration
		? Registry.FindDomain(Registration->DomainName)
		: nullptr;
	if (Descriptor && Descriptor->CanMoveTransition)
	{
		FString DomainError;
		if (!Descriptor->CanMoveTransition(*Transition, TransitionIndex, Offset, DomainError))
		{
			OutError = DomainError;
			return false;
		}
	}
	if (!IsWritableTarget(StateIdentity, OutError)) return false;

	const FScopedTransaction Transaction(NSLOCTEXT("FluxPrime", "MoveTransition", "Reorder state transition"));
	StateIdentity->SetFlags(RF_Transactional);
	StateIdentity->Modify();
	Transition->MoveTransitionFragment(TransitionIndex, Offset);
	StateIdentity->PostEditChange();
	StateIdentity->MarkPackageDirty();
	return true;
}
