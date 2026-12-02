// Copyright Epic Games, Inc. All Rights Reserved.

#include "Validation/FluxPrimeValidationService.h"

#include "AnimToTextureDataAsset.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Domains/Crowds/Data/FluxPrimeCrowdsIdentity.h"
#include "Domains/Crowds/Modules/FluxPrimeCrowdsDataModule.h"
#include "Domains/Crowds/Modules/FluxPrimeCrowdsSystemsModule.h"
#include "Domains/Crowds/Systems/FluxPrimeCrowdsAbilitySystem.h"
#include "Domains/Crowds/Systems/FluxPrimeCrwodsAnimationNotifySystem.h"
#include "Domains/Crowds/Systems/FluxPrimeCrowdsSnapshotSystem.h"
#include "Domains/Crowds/Systems/FluxPrimeCrowdsTargetSystem.h"
#include "Domains/Crowds/Systems/Ability/FluxPrimeCrowdsMeleAbility.h"
#include "Domains/Crowds/Systems/Ability/FluxPrimeCrowdsProjectileAbility.h"
#include "Domains/Crowds/Systems/Notify/FluxPrimeCrowdsNotifyAbility.h"
#include "Domains/Crowds/Systems/State/FluxPrimeCrowdsStateTransition.h"
#include "Domains/Crowds/Systems/State/StateLogics/FluxPrimeCrowdsAbilityState.h"
#include "Domains/Crowds/Systems/State/StateLogics/FluxPrimeCrowdsDeadState.h"
#include "Domains/Crowds/Systems/State/StateLogics/FluxPrimeCrowdsIdleState.h"
#include "Domains/Crowds/Systems/State/StateLogics/FluxPrimeCrowdsWalkState.h"
#include "Domains/Crowds/Systems/State/TransitionLogics/FluxPrimeCrowdsAbilityTransition.h"
#include "Domains/Crowds/Systems/State/TransitionLogics/FluxPrimeCrowdsDeadTransition.h"
#include "Domains/Crowds/Systems/State/TransitionLogics/FluxPrimeCrowdsDistanceTransition.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Generics/Systems/Animation/FluxPrimeBaseAnimationNotifySystem.h"
#include "Generics/Systems/Animation/FluxPrimeNotifyBase.h"
#include "Generics/Systems/FluxPrimeGroundHeightSystem.h"
#include "Generics/Systems/FluxPrimeMovementSystem.h"
#include "Generics/Systems/FluxPrimeRaycastSystem.h"
#include "Generics/Systems/FluxPrimeRenderSystem.h"
#include "Generics/Systems/FluxPrimeVisualInterpolationSystem.h"
#include "Misc/PackageName.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UnrealType.h"

namespace
{
	constexpr int32 MaxCatalogEntries = 128;
	constexpr int32 MaxPoolOrSize = 32767;
	constexpr int32 MaxFrameIndex = 65535;

	struct FFluxPrimeConsumerConfig
	{
		const FFluxPrimeDataConfig* Config = nullptr;
		FString Path;
		bool bServer = true;
		bool bClient = true;
		const UObject* Owner = nullptr;
	};

	bool DoesSoftReferenceResolve(const FSoftObjectPath& Path, UObject*& OutObject)
	{
		OutObject = nullptr;
		if (!Path.IsValid()) return false;

		OutObject = Path.ResolveObject();
		if (OutObject) return true;

		return FPackageName::DoesPackageExist(Path.GetLongPackageName());
	}

	bool IsSupportedState(const UScriptStruct* Struct)
	{
		return Struct == FFluxPrimeCrowdsWalkState::StaticStruct() ||
			Struct == FFluxPrimeCrowdsAbilityState::StaticStruct() ||
			Struct == FFluxPrimeCrowdsIdleState::StaticStruct() ||
			Struct == FFluxPrimeCrowdsDeadState::StaticStruct();
	}

	bool IsSupportedTransition(const UScriptStruct* Struct)
	{
		return Struct == FFluxPrimeCrowdsDistanceTransition::StaticStruct() ||
			Struct == FFluxPrimeCrowdsDeadTransition::StaticStruct();
	}

	bool IsSystemActiveForRole(const FInstancedStruct& Fragment, const EFluxPrimeValidationRole Role)
	{
		const FFluxPrimeBaseSystem* Base = Fragment.GetPtr<FFluxPrimeBaseSystem>();
		if (!Base) return false;
		return Role == EFluxPrimeValidationRole::Client ? Base->AvailableOnLocalClient : Base->AvailableOnLocalServer;
	}

	const TArray<FInstancedStruct>* GetSystemFragments(const FFluxPrimeResolvedProfile& Context)
	{
		return Context.SystemsConfiguration ? &Context.SystemsConfiguration->SystemFragments : nullptr;
	}

	const FFluxPrimeDataConfigEditor* FindSchemaEntry(const UFluxPrimeDataStoreConfiguration* DataStore,
		const FGameplayTag Tag)
	{
		if (!DataStore) return nullptr;
		return DataStore->DataConfigEditors.FindByPredicate([Tag](const FFluxPrimeDataConfigEditor& Entry)
		{
			return Entry.DataTag == Tag;
		});
	}

	/** Depth-limited reflection walk over FFluxPrimeDataConfig members. */
	void CollectDataConfigsFromStruct(const UScriptStruct* Struct, const void* Data, const FString& Path,
		const bool bServer, const bool bClient, const UObject* Owner,
		TArray<FFluxPrimeConsumerConfig>& Out, const int32 Depth)
	{
		if (!Struct || !Data || Depth > 4) return;

		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			FProperty* Property = *It;
			const FString PropertyPath = Path.IsEmpty()
				? Property->GetName()
				: FString::Printf(TEXT("%s.%s"), *Path, *Property->GetName());

			if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				if (StructProperty->Struct == FFluxPrimeDataConfig::StaticStruct())
				{
					FFluxPrimeConsumerConfig Consumer;
					Consumer.Config = StructProperty->ContainerPtrToValuePtr<FFluxPrimeDataConfig>(Data);
					Consumer.Path = PropertyPath;
					Consumer.bServer = bServer;
					Consumer.bClient = bClient;
					Consumer.Owner = Owner;
					Out.Add(Consumer);
					continue;
				}

				if (StructProperty->Struct == FInstancedStruct::StaticStruct())
				{
					const FInstancedStruct* Instanced = StructProperty->ContainerPtrToValuePtr<FInstancedStruct>(Data);
					if (Instanced && Instanced->IsValid())
					{
						CollectDataConfigsFromStruct(Instanced->GetScriptStruct(), Instanced->GetMemory(),
							PropertyPath, bServer, bClient, Owner, Out, Depth + 1);
					}
					continue;
				}

				CollectDataConfigsFromStruct(StructProperty->Struct,
					StructProperty->ContainerPtrToValuePtr<void>(Data), PropertyPath,
					bServer, bClient, Owner, Out, Depth + 1);
				continue;
			}

			const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property);
			if (!ArrayProperty) continue;

			const FStructProperty* InnerStruct = CastField<FStructProperty>(ArrayProperty->Inner);
			if (!InnerStruct) continue;

			FScriptArrayHelper Helper(ArrayProperty, ArrayProperty->ContainerPtrToValuePtr<void>(Data));
			for (int32 Index = 0; Index < Helper.Num(); ++Index)
			{
				const FString ElementPath = FString::Printf(TEXT("%s[%d]"), *PropertyPath, Index);
				void* Element = Helper.GetRawPtr(Index);

				if (InnerStruct->Struct == FFluxPrimeDataConfig::StaticStruct())
				{
					FFluxPrimeConsumerConfig Consumer;
					Consumer.Config = static_cast<const FFluxPrimeDataConfig*>(Element);
					Consumer.Path = ElementPath;
					Consumer.bServer = bServer;
					Consumer.bClient = bClient;
					Consumer.Owner = Owner;
					Out.Add(Consumer);
					continue;
				}

				if (InnerStruct->Struct == FInstancedStruct::StaticStruct())
				{
					const FInstancedStruct* Instanced = static_cast<const FInstancedStruct*>(Element);
					if (Instanced && Instanced->IsValid())
					{
						CollectDataConfigsFromStruct(Instanced->GetScriptStruct(), Instanced->GetMemory(),
							ElementPath, bServer, bClient, Owner, Out, Depth + 1);
					}
					continue;
				}

				CollectDataConfigsFromStruct(InnerStruct->Struct, Element, ElementPath,
					bServer, bClient, Owner, Out, Depth + 1);
			}
		}
	}

	void CollectManagerConsumers(const UFluxPrimeModuleConfiguration* Manager, TArray<FFluxPrimeConsumerConfig>& Out)
	{
		if (!Manager) return;

		for (const FInstancedStruct& Fragment : Manager->ModuleFragments)
		{
			if (const FFluxPrimeCrowdsDataModule* DataModule = Fragment.GetPtr<FFluxPrimeCrowdsDataModule>())
			{
				CollectDataConfigsFromStruct(FFluxPrimeCrowdsDataModule::StaticStruct(), DataModule,
					TEXT("ModuleFragments[Data]"), true, true, Manager, Out, 0);
				continue;
			}

			const FFluxPrimeCrowdsSystemsModule* SystemsModule = Fragment.GetPtr<FFluxPrimeCrowdsSystemsModule>();
			if (!SystemsModule || !SystemsModule->GetSystemsConfiguration()) continue;

			const TArray<FInstancedStruct>& Systems = SystemsModule->GetSystemsConfiguration()->SystemFragments;
			for (int32 Index = 0; Index < Systems.Num(); ++Index)
			{
				const FFluxPrimeBaseSystem* Base = Systems[Index].GetPtr<FFluxPrimeBaseSystem>();
				if (!Base) continue;

				CollectDataConfigsFromStruct(Systems[Index].GetScriptStruct(), Systems[Index].GetMemory(),
					FString::Printf(TEXT("SystemFragments[%d]"), Index),
					Base->AvailableOnLocalServer, Base->AvailableOnLocalClient, Manager, Out, 0);
			}
		}
	}

	FString EntryPath(const int32 Index)
	{
		return FString::Printf(TEXT("ArchetypeEntityCatalog[%d]"), Index);
	}

	const UFluxPrimeAnimationData* ResolveAnimationData(const UFluxPrimeCrowdsIdentity* Identity)
	{
		if (!Identity || Identity->AnimationData.IsNull()) return nullptr;
		return Identity->AnimationData.LoadSynchronous();
	}
}

bool FFluxPrimeValidationReport::HasErrors() const
{
	return Diagnostics.ContainsByPredicate([](const FFluxPrimeDiagnostic& Diagnostic)
	{
		return Diagnostic.IsError();
	});
}

bool FFluxPrimeValidationReport::HasWarnings() const
{
	return Diagnostics.ContainsByPredicate([](const FFluxPrimeDiagnostic& Diagnostic)
	{
		return Diagnostic.IsWarning();
	});
}

int32 FFluxPrimeValidationReport::CountErrors() const
{
	int32 Count = 0;
	for (const FFluxPrimeDiagnostic& Diagnostic : Diagnostics)
	{
		if (Diagnostic.IsError()) ++Count;
	}
	return Count;
}

int32 FFluxPrimeValidationReport::CountWarnings() const
{
	int32 Count = 0;
	for (const FFluxPrimeDiagnostic& Diagnostic : Diagnostics)
	{
		if (Diagnostic.IsWarning()) ++Count;
	}
	return Count;
}

void FFluxPrimeValidationReport::Add(FFluxPrimeDiagnostic Diagnostic)
{
	Diagnostics.Add(MoveTemp(Diagnostic));
}

void FFluxPrimeValidationReport::Add(const EFluxPrimeDiagnosticSeverity Severity, const FName Code,
	const FString& Message, const EFluxPrimeValidationRole InRole, const UObject* Asset, const FString& Field,
	const FString& Correction)
{
	Diagnostics.Add(FluxPrimeEditor::MakeDiagnostic(Severity, Code, Message, InRole, Asset, Field, Correction));
}

void FFluxPrimeValidationReport::Append(const TArray<FFluxPrimeDiagnostic>& InDiagnostics)
{
	Diagnostics.Append(InDiagnostics);
}

void FFluxPrimeValidationReport::Append(const FFluxPrimeValidationReport& Other)
{
	Diagnostics.Append(Other.Diagnostics);
}

FString FFluxPrimeValidationReport::ToSummary() const
{
	if (Diagnostics.IsEmpty())
	{
		return FString::Printf(TEXT("%s: no findings."), *ProfileName.ToString());
	}

	return FString::Printf(TEXT("%s: %d error(s), %d warning(s)."),
		*ProfileName.ToString(), CountErrors(), CountWarnings());
}

void FFluxPrimeGlobalRegistry::Build(const UFluxPrimeEntityCatalogConfiguration* Catalog)
{
	StateTags.Reset();
	NotifyTags.Reset();
	StateIds.Reset();
	NotifyIds.Reset();

	if (!Catalog) return;

	auto RegisterState = [this](const FGameplayTag Tag)
	{
		if (!Tag.IsValid() || StateIds.Contains(Tag)) return;
		StateIds.Add(Tag, StateTags.Num());
		StateTags.Add(Tag);
	};

	auto RegisterNotify = [this](const FGameplayTag Tag)
	{
		if (!Tag.IsValid() || NotifyIds.Contains(Tag)) return;
		NotifyIds.Add(Tag, NotifyTags.Num());
		NotifyTags.Add(Tag);
	};

	for (const FFluxPrimeArchetypeEntityCatalog& Entry : Catalog->ArchetypeEntityCatalog)
	{
		const UFluxPrimeCrowdsIdentity* Identity = Cast<UFluxPrimeCrowdsIdentity>(Entry.EntityIdentity);
		if (!Identity) continue;

		if (Identity->StateIdentity)
		{
			for (const FFluxPrimeStateDataEditor& StateData : Identity->StateIdentity->StateData)
			{
				RegisterState(StateData.IdentityState);
			}
		}

		if (const UFluxPrimeAnimationData* AnimationData = ResolveAnimationData(Identity))
		{
			for (const FFluxPrimeAnimationDefinition& Definition : AnimationData->DataAnimations)
			{
				for (const FFluxCrowdsAnimationNotify& Notify : Definition.AnimationNotifies)
				{
					RegisterNotify(Notify.AnimationNotifyTag);
				}
			}
		}
	}
}

namespace
{
	void ValidateCatalog(const FFluxPrimeResolvedProfile& Context,
		const UFluxPrimeEntityCatalogConfiguration* Catalog, const FFluxPrimeGlobalRegistry& Registry,
		FFluxPrimeValidationReport& Report)
	{
		if (!Catalog) return;

		const TArray<FFluxPrimeArchetypeEntityCatalog>& Entries = Catalog->ArchetypeEntityCatalog;
		if (Entries.IsEmpty())
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.Empty"),
				TEXT("The catalog has no entries; the manager cannot initialize."),
				EFluxPrimeValidationRole::Any, Catalog, TEXT("ArchetypeEntityCatalog"),
				TEXT("Add at least one archetype entry."));
			return;
		}

		if (Entries.Num() > MaxCatalogEntries)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.TooManyEntries"),
				FString::Printf(TEXT("The catalog has %d entries; ordinals travel as int8 and the limit is %d."),
					Entries.Num(), MaxCatalogEntries),
				EFluxPrimeValidationRole::Any, Catalog, TEXT("ArchetypeEntityCatalog"),
				TEXT("Split the catalog or remove entries so the ordinal stays within 0..127."));
		}

		TSet<FName> IdentityNames;

		for (int32 Index = 0; Index < Entries.Num(); ++Index)
		{
			const FFluxPrimeArchetypeEntityCatalog& Entry = Entries[Index];
			const FString Path = EntryPath(Index);

			if (Entry.TotalEntityOnPool < 1 || Entry.TotalEntityOnPool > MaxPoolOrSize)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.PoolRange"),
					FString::Printf(TEXT("Catalog entry %d has pool capacity %d; the int16 carrier requires 1..%d."),
						Index, Entry.TotalEntityOnPool, MaxPoolOrSize),
					EFluxPrimeValidationRole::Any, Catalog, Path + TEXT(".TotalEntityOnPool"),
					TEXT("Set a pool capacity between 1 and 32767."));
			}

			const UFluxPrimeCrowdsIdentity* Identity = Cast<UFluxPrimeCrowdsIdentity>(Entry.EntityIdentity);
			if (!Entry.EntityIdentity)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.NullIdentity"),
					FString::Printf(TEXT("Catalog entry %d has no identity."), Index),
					EFluxPrimeValidationRole::Any, Catalog, Path + TEXT(".EntityIdentity"),
					TEXT("Assign a UFluxPrimeCrowdsIdentity."));
				continue;
			}

			if (!Identity && Context.ManagerConfiguration && Context.ManagerConfiguration->ModuleFragments.ContainsByPredicate(
				[](const FInstancedStruct& Fragment) { return Fragment.GetPtr<FFluxPrimeCrowdsSystemsModule>() != nullptr; }))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.IdentityClass"),
					FString::Printf(TEXT("Catalog entry %d holds %s; the crowds manager requires UFluxPrimeCrowdsIdentity."),
						Index, *Entry.EntityIdentity->GetClass()->GetName()),
					EFluxPrimeValidationRole::Any, Catalog, Path + TEXT(".EntityIdentity"),
					TEXT("Replace the entry with a UFluxPrimeCrowdsIdentity."));
				continue;
			}

			const UFluxPrimeBaseEntityConfiguration* BaseIdentity = Entry.EntityIdentity;
			if (!Identity)
			{
				if (BaseIdentity->Identity.IsNone())
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.IdentityNameEmpty"),
						TEXT("The identity name is empty."), EFluxPrimeValidationRole::Any, BaseIdentity, TEXT("Identity"));
				else if (IdentityNames.Contains(BaseIdentity->Identity))
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.IdentityNameDuplicate"),
						TEXT("The identity name is already used in this session."), EFluxPrimeValidationRole::Any, BaseIdentity, TEXT("Identity"));
				IdentityNames.Add(BaseIdentity->Identity);
				continue;
			}

			if (Identity->Identity.IsNone())
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.IdentityNameEmpty"),
					FString::Printf(TEXT("Catalog entry %d has an empty Identity name."), Index),
					EFluxPrimeValidationRole::Any, Identity, TEXT("Identity"),
					TEXT("Set a unique Identity name."));
			}
			else if (IdentityNames.Contains(Identity->Identity))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.IdentityNameDuplicate"),
					FString::Printf(TEXT("Catalog entry %d repeats identity name '%s'."),
						Index, *Identity->Identity.ToString()),
					EFluxPrimeValidationRole::Any, Identity, TEXT("Identity"),
					TEXT("Give each archetype a unique Identity name."));
			}
			else
			{
				IdentityNames.Add(Identity->Identity);
			}

			if (!Identity->StateIdentity)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.StateMissing"),
					FString::Printf(TEXT("Identity '%s' has no StateIdentity."), *Identity->Identity.ToString()),
					EFluxPrimeValidationRole::Any, Identity, TEXT("StateIdentity"),
					TEXT("Assign a state identity that declares the archetype's states."));
			}

			UObject* ResolvedMesh = nullptr;
			if (Identity->Mesh.IsNull() || !DoesSoftReferenceResolve(Identity->Mesh.ToSoftObjectPath(), ResolvedMesh))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.MeshUnresolved"),
					FString::Printf(TEXT("Identity '%s' has no resolvable mesh."), *Identity->Identity.ToString()),
					EFluxPrimeValidationRole::Any, Identity, TEXT("Mesh"),
					TEXT("Assign a static mesh that exists on disk."));
			}

			UObject* ResolvedAnimation = nullptr;
			if (Identity->AnimationData.IsNull() ||
				!DoesSoftReferenceResolve(Identity->AnimationData.ToSoftObjectPath(), ResolvedAnimation))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.VATUnresolved"),
					FString::Printf(TEXT("Identity '%s' has no resolvable VAT animation asset."),
						*Identity->Identity.ToString()),
					EFluxPrimeValidationRole::Any, Identity, TEXT("AnimationData"),
					TEXT("Assign a UFluxPrimeAnimationData asset."));
			}

			if (Identity->Size < 1 || Identity->Size > MaxPoolOrSize)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.SizeRange"),
					FString::Printf(TEXT("Identity '%s' has size %d; the int16 size buffer requires 1..%d."),
						*Identity->Identity.ToString(), Identity->Size, MaxPoolOrSize),
					EFluxPrimeValidationRole::Any, Identity, TEXT("Size"),
					TEXT("Set Size between 1 and 32767."));
			}

			if (Identity->Health < 1 || Identity->Health > MaxPoolOrSize)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.HealthRange"),
					FString::Printf(TEXT("Identity '%s' has health %d; spawned entities carry health in int16 and require 1..%d."),
						*Identity->Identity.ToString(), Identity->Health, MaxPoolOrSize),
					EFluxPrimeValidationRole::Any, Identity, TEXT("Health"),
					TEXT("Set Health between 1 and 32767, or keep the archetype out of the spawner."));
			}

			(void)Registry;
		}
	}

	void ValidateState(const FFluxPrimeResolvedProfile& Context, const UFluxPrimeEntityCatalogConfiguration* Catalog,
		const FFluxPrimeGlobalRegistry& Registry, FFluxPrimeValidationReport& Report)
	{
		if (!Catalog) return;

		if (Registry.StateTags.Num() > FluxPrimeMaxGlobalStateCount)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.RegistryTooLarge"),
				FString::Printf(TEXT("The global state table has %d tags; ids travel as int8 and the limit is %d."),
					Registry.StateTags.Num(), FluxPrimeMaxGlobalStateCount),
				EFluxPrimeValidationRole::Any, Catalog, TEXT("ArchetypeEntityCatalog"),
				TEXT("Remove unused state tags from the catalog's state identities."));
		}

		for (int32 Index = 0; Index < Catalog->ArchetypeEntityCatalog.Num(); ++Index)
		{
			const FFluxPrimeArchetypeEntityCatalog& Entry = Catalog->ArchetypeEntityCatalog[Index];
			const UFluxPrimeCrowdsIdentity* Identity = Cast<UFluxPrimeCrowdsIdentity>(Entry.EntityIdentity);
			if (!Identity || !Identity->StateIdentity) continue;

			const UFluxPrimeStateConfiguration* StateIdentity = Identity->StateIdentity;
			TSet<FGameplayTag> AuthoredTags;
			TSet<FGameplayTag> ReachableTags;

			for (const FFluxPrimeStateDataEditor& StateData : StateIdentity->StateData)
			{
				const FString Field = FString::Printf(TEXT("%s.StateData"), *EntryPath(Index));

				if (!StateData.IdentityState.IsValid())
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.TagEmpty"),
						FString::Printf(TEXT("Archetype %d has a state entry with an empty tag."), Index),
						EFluxPrimeValidationRole::Any, StateIdentity, Field,
						TEXT("Assign a state tag."));
				}
				else if (AuthoredTags.Contains(StateData.IdentityState))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.TagDuplicate"),
						FString::Printf(TEXT("Archetype %d authors state tag '%s' more than once."),
							Index, *StateData.IdentityState.ToString()),
						EFluxPrimeValidationRole::Any, StateIdentity, Field,
						TEXT("Keep one entry per state tag."));
				}
				else
				{
					AuthoredTags.Add(StateData.IdentityState);
				}

				const UScriptStruct* StateStruct = StateData.State.GetScriptStruct();
				if (!StateStruct)
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.EmptyStateFragment"),
						FString::Printf(TEXT("Archetype %d state '%s' has no state fragment."),
							Index, *StateData.IdentityState.ToString()),
						EFluxPrimeValidationRole::Any, StateIdentity, Field + TEXT(".State"),
						TEXT("Assign a crowds state fragment (Walk, Ability, Idle, or Dead)."));
				}
				else if (!IsSupportedState(StateStruct))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.UnsupportedState"),
						FString::Printf(TEXT("Archetype %d state '%s' uses %s, which the crowds state machine does not register."),
							Index, *StateData.IdentityState.ToString(), *StateStruct->GetName()),
						EFluxPrimeValidationRole::Any, StateIdentity, Field + TEXT(".State"),
						TEXT("Use FFluxPrimeCrowdsWalkState, FFluxPrimeCrowdsAbilityState, FFluxPrimeCrowdsIdleState, or FFluxPrimeCrowdsDeadState."));
				}

				const UScriptStruct* TransitionStruct = StateData.Transition.GetScriptStruct();
				if (TransitionStruct && TransitionStruct != FFluxPrimeCrowdsStateTransition::StaticStruct())
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.UnsupportedTransition"),
						FString::Printf(TEXT("Archetype %d state '%s' uses transition type %s; only FFluxPrimeCrowdsStateTransition is registered."),
							Index, *StateData.IdentityState.ToString(), *TransitionStruct->GetName()),
						EFluxPrimeValidationRole::Any, StateIdentity, Field + TEXT(".Transition"),
						TEXT("Use FFluxPrimeCrowdsStateTransition."));
				}
				else if (const FFluxPrimeCrowdsStateTransition* Transition =
					StateData.Transition.GetPtr<FFluxPrimeCrowdsStateTransition>())
				{
					for (const FFluxPrimeTransitionFragment& Fragment : Transition->GetTransitionFragments())
					{
						const UScriptStruct* FragmentStruct = Fragment.TransitionFragment.GetScriptStruct();
						if (!FragmentStruct)
						{
							Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.EmptyTransitionFragment"),
								FString::Printf(TEXT("Archetype %d state '%s' has an empty transition fragment."),
									Index, *StateData.IdentityState.ToString()),
								EFluxPrimeValidationRole::Any, StateIdentity, Field + TEXT(".Transition"),
								TEXT("Assign a distance or dead transition, or remove the entry."));
							continue;
						}

						if (FragmentStruct == FFluxPrimeCrowdsAbilityTransition::StaticStruct())
						{
							Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.AbilityTransitionUnsupported"),
								FString::Printf(TEXT("Archetype %d state '%s' uses FFluxPrimeCrowdsAbilityTransition, which Crowds does not register."),
									Index, *StateData.IdentityState.ToString()),
								EFluxPrimeValidationRole::Any, StateIdentity, Field + TEXT(".Transition"),
								TEXT("Remove the ability transition or replace it with a registered transition."));
						}
						else if (!IsSupportedTransition(FragmentStruct))
						{
							Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.UnsupportedTransitionFragment"),
								FString::Printf(TEXT("Archetype %d state '%s' uses transition fragment %s, which Crowds does not register."),
									Index, *StateData.IdentityState.ToString(), *FragmentStruct->GetName()),
								EFluxPrimeValidationRole::Any, StateIdentity, Field + TEXT(".Transition"),
								TEXT("Use FFluxPrimeCrowdsDistanceTransition or FFluxPrimeCrowdsDeadTransition."));
						}

						if (!Fragment.FromStateTag.IsValid() || !Registry.HasState(Fragment.FromStateTag))
						{
							Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.TransitionFromUnregistered"),
								FString::Printf(TEXT("Archetype %d transition source '%s' is empty or not in the global state table."),
									Index, *Fragment.FromStateTag.ToString()),
								EFluxPrimeValidationRole::Any, StateIdentity, Field + TEXT(".Transition"),
								TEXT("Author the source state in some archetype's state identity."));
						}

						if (!Fragment.ToStateTag.IsValid() || !Registry.HasState(Fragment.ToStateTag))
						{
							Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.TransitionToUnregistered"),
								FString::Printf(TEXT("Archetype %d transition destination '%s' is empty or not in the global state table."),
									Index, *Fragment.ToStateTag.ToString()),
								EFluxPrimeValidationRole::Any, StateIdentity, Field + TEXT(".Transition"),
								TEXT("Author the destination state in some archetype's state identity."));
						}
					}
				}
			}

			// Reachability is informational: spawn states come from the workflow, not from the asset.
			if (AuthoredTags.Num() > 1 && !StateIdentity->StateData.IsEmpty())
			{
				ReachableTags.Add(StateIdentity->StateData[0].IdentityState);
				bool bGrew = true;
				while (bGrew)
				{
					bGrew = false;
					for (const FFluxPrimeStateDataEditor& StateData : StateIdentity->StateData)
					{
						const FFluxPrimeCrowdsStateTransition* Transition =
							StateData.Transition.GetPtr<FFluxPrimeCrowdsStateTransition>();
						if (!Transition || !ReachableTags.Contains(StateData.IdentityState)) continue;

						for (const FFluxPrimeTransitionFragment& Fragment : Transition->GetTransitionFragments())
						{
							if (ReachableTags.Contains(Fragment.ToStateTag)) continue;
							ReachableTags.Add(Fragment.ToStateTag);
							bGrew = true;
						}
					}
				}

				for (const FGameplayTag Tag : AuthoredTags)
				{
					if (ReachableTags.Contains(Tag)) continue;
					Report.Add(EFluxPrimeDiagnosticSeverity::Info, TEXT("State.Unreachable"),
						FString::Printf(TEXT("Archetype %d state '%s' is not reachable from the first authored state."),
							Index, *Tag.ToString()),
						EFluxPrimeValidationRole::Any, StateIdentity, FString::Printf(TEXT("%s.StateData"), *EntryPath(Index)),
						TEXT("Confirm the spawn workflow starts in this state, or add a transition to it."));
				}
			}
		}
	}

	void ValidateVAT(const FFluxPrimeResolvedProfile& Context, const UFluxPrimeEntityCatalogConfiguration* Catalog,
		const FFluxPrimeGlobalRegistry& Registry, FFluxPrimeValidationReport& Report)
	{
		if (!Catalog) return;

		for (int32 Index = 0; Index < Catalog->ArchetypeEntityCatalog.Num(); ++Index)
		{
			const UFluxPrimeCrowdsIdentity* Identity =
				Cast<UFluxPrimeCrowdsIdentity>(Catalog->ArchetypeEntityCatalog[Index].EntityIdentity);
			if (!Identity) continue;

			const UFluxPrimeAnimationData* AnimationData = ResolveAnimationData(Identity);
			if (!AnimationData) continue;

			TSet<FGameplayTag> AuthoredTags;

			for (int32 DefinitionIndex = 0; DefinitionIndex < AnimationData->DataAnimations.Num(); ++DefinitionIndex)
			{
				const FFluxPrimeAnimationDefinition& Definition = AnimationData->DataAnimations[DefinitionIndex];
				const FString Field = FString::Printf(TEXT("DataAnimations[%d]"), DefinitionIndex);

				if (!Definition.StateTag.IsValid())
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.StateTagEmpty"),
						FString::Printf(TEXT("VAT %s entry %d has an empty StateTag."),
							*AnimationData->GetName(), DefinitionIndex),
						EFluxPrimeValidationRole::Any, AnimationData, Field,
						TEXT("Assign the state tag this clip plays."));
				}
				else if (!Registry.HasState(Definition.StateTag))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.StateTagUnregistered"),
						FString::Printf(TEXT("VAT %s plays state '%s', which no catalog state identity authors."),
							*AnimationData->GetName(), *Definition.StateTag.ToString()),
						EFluxPrimeValidationRole::Any, AnimationData, Field,
						TEXT("Author the state in the archetype's state identity, or remove the VAT entry."));
				}

				if (Definition.StateTag.IsValid())
				{
					if (AuthoredTags.Contains(Definition.StateTag))
					{
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.StateTagDuplicate"),
							FString::Printf(TEXT("VAT %s authors state '%s' more than once."),
								*AnimationData->GetName(), *Definition.StateTag.ToString()),
							EFluxPrimeValidationRole::Any, AnimationData, Field,
							TEXT("Keep one animation entry per state tag."));
					}
					else
					{
						AuthoredTags.Add(Definition.StateTag);
					}
				}

				if (Definition.AnimationIndex < 0)
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.AnimationIndexNegative"),
						FString::Printf(TEXT("VAT %s state '%s' has negative AnimationIndex %d."),
							*AnimationData->GetName(), *Definition.StateTag.ToString(), Definition.AnimationIndex),
						EFluxPrimeValidationRole::Any, AnimationData, Field,
						TEXT("Set AnimationIndex to a clip index in the AnimToTexture asset."));
				}
				else if (!AnimationData->Animations.IsEmpty() &&
					!AnimationData->Animations.IsValidIndex(Definition.AnimationIndex))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.AnimationIndexOutOfRange"),
						FString::Printf(TEXT("VAT %s state '%s' uses AnimationIndex %d but the asset has %d clips."),
							*AnimationData->GetName(), *Definition.StateTag.ToString(), Definition.AnimationIndex,
							AnimationData->Animations.Num()),
						EFluxPrimeValidationRole::Any, AnimationData, Field,
						TEXT("Select an existing clip index."));
				}

				if (Definition.AnimationStartFrame < 0 ||
					Definition.AnimationEndFrame < Definition.AnimationStartFrame ||
					Definition.AnimationEndFrame > MaxFrameIndex)
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.FrameRange"),
						FString::Printf(TEXT("VAT %s state '%s' has frames %d-%d; require 0 <= Start <= End <= %d."),
							*AnimationData->GetName(), *Definition.StateTag.ToString(),
							Definition.AnimationStartFrame, Definition.AnimationEndFrame, MaxFrameIndex),
						EFluxPrimeValidationRole::Any, AnimationData, Field,
						TEXT("Fix the frame range."));
				}
				else if (AnimationData->Animations.IsValidIndex(Definition.AnimationIndex))
				{
					const FAnimToTextureAnimInfo& Clip = AnimationData->Animations[Definition.AnimationIndex];
					if (Definition.AnimationStartFrame < Clip.StartFrame ||
						Definition.AnimationEndFrame > Clip.EndFrame)
					{
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.FrameOutsideClip"),
							FString::Printf(TEXT("VAT %s state '%s' frames %d-%d fall outside clip %d (%d-%d)."),
								*AnimationData->GetName(), *Definition.StateTag.ToString(),
								Definition.AnimationStartFrame, Definition.AnimationEndFrame,
								Definition.AnimationIndex, Clip.StartFrame, Clip.EndFrame),
							EFluxPrimeValidationRole::Any, AnimationData, Field,
							TEXT("Use a range inside the selected clip."));
					}
				}

				TArray<int32> NotifyFrames;
				for (int32 NotifyIndex = 0; NotifyIndex < FluxAnimationConfig::AnimationArrayCount; ++NotifyIndex)
				{
					const FFluxCrowdsAnimationNotify& Notify = Definition.AnimationNotifies[NotifyIndex];
					if (!Notify.AnimationNotifyTag.IsValid()) continue;

					const FString NotifyField = FString::Printf(TEXT("%s.AnimationNotifies[%d]"), *Field, NotifyIndex);

					if (!Registry.HasNotify(Notify.AnimationNotifyTag))
					{
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.NotifyTagUnregistered"),
							FString::Printf(TEXT("VAT %s state '%s' notify '%s' is not registered by any animation entry."),
								*AnimationData->GetName(), *Definition.StateTag.ToString(),
								*Notify.AnimationNotifyTag.ToString()),
							EFluxPrimeValidationRole::Any, AnimationData, NotifyField,
							TEXT("Register the notify tag on some VAT entry or remove it."));
					}

					if (Notify.AnimationNotifyFrame < Definition.AnimationStartFrame ||
						Notify.AnimationNotifyFrame > Definition.AnimationEndFrame)
					{
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.NotifyOutsideClip"),
							FString::Printf(TEXT("VAT %s state '%s' notify '%s' frame %d is outside %d-%d."),
								*AnimationData->GetName(), *Definition.StateTag.ToString(),
								*Notify.AnimationNotifyTag.ToString(), Notify.AnimationNotifyFrame,
								Definition.AnimationStartFrame, Definition.AnimationEndFrame),
							EFluxPrimeValidationRole::Any, AnimationData, NotifyField,
							TEXT("Move the notify inside the clip's frame range."));
					}

					if (NotifyFrames.Contains(Notify.AnimationNotifyFrame))
					{
						Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("VAT.NotifyOverlap"),
							FString::Printf(TEXT("VAT %s state '%s' has several notifies on frame %d; the runtime stores one pending notify per row."),
								*AnimationData->GetName(), *Definition.StateTag.ToString(), Notify.AnimationNotifyFrame),
							EFluxPrimeValidationRole::Any, AnimationData, NotifyField,
							TEXT("Space the notify frames so each event can dispatch."));
					}
					else
					{
						NotifyFrames.Add(Notify.AnimationNotifyFrame);
					}
				}
			}

			if (Identity->StateIdentity)
			{
				for (const FFluxPrimeStateDataEditor& StateData : Identity->StateIdentity->StateData)
				{
					if (!StateData.IdentityState.IsValid() || AuthoredTags.Contains(StateData.IdentityState)) continue;

					Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("VAT.MissingStateMapping"),
						FString::Printf(TEXT("VAT %s has no clip for state '%s'; that state renders the previous animation."),
							*AnimationData->GetName(), *StateData.IdentityState.ToString()),
						EFluxPrimeValidationRole::Any, AnimationData, TEXT("DataAnimations"),
						TEXT("Add an animation entry for the state."));
				}
			}
		}
	}

	void ValidateDatastoreSchema(const FFluxPrimeResolvedProfile& Context, FFluxPrimeValidationReport& Report)
	{
		const UFluxPrimeDataStoreConfiguration* DataStore = Context.DataStoreIdentity;
		if (!DataStore) return;

		TSet<FGameplayTag> SeenTags;
		for (const FFluxPrimeDataConfigEditor& Entry : DataStore->DataConfigEditors)
		{
			if (!Entry.DataTag.IsValid())
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.TagEmpty"),
					FString::Printf(TEXT("Datastore %s has an entry with an empty tag."), *DataStore->GetName()),
					EFluxPrimeValidationRole::Any, DataStore, TEXT("DataConfigEditors"),
					TEXT("Assign a tag or remove the entry."));
			}
			else if (SeenTags.Contains(Entry.DataTag))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.TagDuplicate"),
					FString::Printf(TEXT("Datastore %s declares tag '%s' more than once."),
						*DataStore->GetName(), *Entry.DataTag.ToString()),
					EFluxPrimeValidationRole::Any, DataStore, TEXT("DataConfigEditors"),
					TEXT("Keep one schema entry per tag."));
			}
			else
			{
				SeenTags.Add(Entry.DataTag);
			}

			if (!Entry.StructType)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.StructTypeMissing"),
					FString::Printf(TEXT("Datastore %s tag '%s' has no struct type."),
						*DataStore->GetName(), *Entry.DataTag.ToString()),
					EFluxPrimeValidationRole::Any, DataStore, TEXT("DataConfigEditors"),
					TEXT("Assign the struct that occupies this buffer."));
			}
		}

	}

	void ValidateDatastoreConsumers(const FFluxPrimeResolvedProfile& Context, const EFluxPrimeValidationRole Role,
		FFluxPrimeValidationReport& Report)
	{
		const UFluxPrimeDataStoreConfiguration* DataStore = Context.DataStoreIdentity;
		if (!DataStore || !Context.ManagerConfiguration) return;

		TArray<FFluxPrimeConsumerConfig> Consumers;
		CollectManagerConsumers(Context.ManagerConfiguration, Consumers);

		for (const FFluxPrimeConsumerConfig& Consumer : Consumers)
		{
			if (!Consumer.Config) continue;
			if (Role == EFluxPrimeValidationRole::Server && !Consumer.bServer) continue;
			if (Role == EFluxPrimeValidationRole::Client && !Consumer.bClient) continue;

			const FFluxPrimeDataConfig& Config = *Consumer.Config;
			if (!Config.EntityDataTag.IsValid())
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.ConsumerTagEmpty"),
					FString::Printf(TEXT("%s requires a tag but none is set."), *Consumer.Path),
					Role, Consumer.Owner, Consumer.Path,
					TEXT("Bind the consumer to a schema tag."));
				continue;
			}

			if (!Config.ExpectedStructType)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.ConsumerTypeMissing"),
					FString::Printf(TEXT("%s reads tag '%s' but declares no expected struct type."),
						*Consumer.Path, *Config.EntityDataTag.ToString()),
					Role, Consumer.Owner, Consumer.Path,
					TEXT("Bind the expected struct type."));
				continue;
			}

			const FFluxPrimeDataConfigEditor* SchemaEntry = FindSchemaEntry(DataStore, Config.EntityDataTag);
			if (!SchemaEntry)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.ConsumerTagMissing"),
					FString::Printf(TEXT("%s reads tag '%s', which the datastore schema does not declare."),
						*Consumer.Path, *Config.EntityDataTag.ToString()),
					Role, Consumer.Owner, Consumer.Path,
					TEXT("Add the tag to the datastore identity."));
				continue;
			}

			if (SchemaEntry->StructType != Config.ExpectedStructType)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.ConsumerTypeMismatch"),
					FString::Printf(TEXT("%s reads tag '%s' as %s, but the schema declares %s."),
						*Consumer.Path, *Config.EntityDataTag.ToString(),
						*Config.ExpectedStructType->GetName(),
						SchemaEntry->StructType ? *SchemaEntry->StructType->GetName() : TEXT("null")),
					Role, Consumer.Owner, Consumer.Path,
					TEXT("Bind the type the schema declares, or change the schema entry."));
			}

			if (Role == EFluxPrimeValidationRole::Client && !SchemaEntry->AvailableOnLocalClient)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.ClientBufferMissing"),
					FString::Printf(TEXT("%s runs on the client and reads tag '%s', which is not allocated on clients."),
						*Consumer.Path, *Config.EntityDataTag.ToString()),
					Role, Consumer.Owner, Consumer.Path,
					TEXT("Enable AvailableOnLocalClient on the schema entry, or stop the consumer from running on clients."));
			}
		}
	}

	void ValidateNotifyRole(const FFluxPrimeResolvedProfile& Context, const EFluxPrimeValidationRole Role,
		const FFluxPrimeGlobalRegistry& Registry, FFluxPrimeValidationReport& Report)
	{
		const TArray<FInstancedStruct>* Systems = GetSystemFragments(Context);
		if (!Systems) return;

		TMap<FGameplayTag, int32> HandlerCounts;
		bool bHasHandler = false;
		bool bHasProducer = false;

		for (const FInstancedStruct& Fragment : *Systems)
		{
			if (!IsSystemActiveForRole(Fragment, Role)) continue;

			if (Fragment.GetPtr<FFluxPrimeAnimationSystem>())
			{
				bHasProducer = true;
			}

			const FFluxPrimeCrwodsAnimationNotifySystem* NotifySystem =
				Fragment.GetPtr<FFluxPrimeCrwodsAnimationNotifySystem>();
			if (!NotifySystem) continue;

			for (const FInstancedStruct& NotifyFragment : NotifySystem->GetNotifyFragments())
			{
				bHasHandler = true;
				const FFluxPrimeNotifyBase* Notify = NotifyFragment.GetPtr<FFluxPrimeNotifyBase>();
				if (!Notify)
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Notify.UnsupportedFragment"),
						FString::Printf(TEXT("Notify fragment %s is not a FFluxPrimeNotifyBase."),
							NotifyFragment.GetScriptStruct() ? *NotifyFragment.GetScriptStruct()->GetName() : TEXT("null")),
						Role, Context.SystemsConfiguration, TEXT("SystemFragments"),
						TEXT("Use a supported notify handler."));
					continue;
				}

				const FGameplayTag Tag = Notify->GetNotifyTag();
				if (!Tag.IsValid())
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Notify.EmptyTag"),
						FString::Printf(TEXT("%s has an empty NotifyTag and can match INDEX_NONE."),
							*NotifyFragment.GetScriptStruct()->GetName()),
						Role, Context.SystemsConfiguration, TEXT("SystemFragments"),
						TEXT("Assign the VAT notify tag this handler consumes."));
					continue;
				}

				if (!Registry.HasNotify(Tag))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Notify.UnregisteredTag"),
						FString::Printf(TEXT("%s consumes notify '%s', which no VAT entry produces."),
							*NotifyFragment.GetScriptStruct()->GetName(), *Tag.ToString()),
						Role, Context.SystemsConfiguration, TEXT("SystemFragments"),
						TEXT("Author the notify tag on a VAT entry or remove the handler."));
				}

				HandlerCounts.FindOrAdd(Tag) += 1;
			}
		}

		for (const TPair<FGameplayTag, int32>& Pair : HandlerCounts)
		{
			if (Pair.Value <= 1) continue;
			Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("Notify.SharedTag"),
				FString::Printf(TEXT("%d handlers consume notify '%s'; the first clears the pending request before the next runs."),
					Pair.Value, *Pair.Key.ToString()),
				Role, Context.SystemsConfiguration, TEXT("SystemFragments"),
				TEXT("Merge the handlers or give each event its own tag."));
		}

		if (bHasHandler && !bHasProducer)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("Notify.NoProducer"),
				TEXT("Notify handlers run on this role but no animation system produces notify events here."),
				Role, Context.SystemsConfiguration, TEXT("SystemFragments"),
				TEXT("Enable the animation system on this role or disable the handlers."));
		}

		if (bHasProducer && !bHasHandler)
		{
			for (const FGameplayTag& Tag : Registry.NotifyTags)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("Notify.NoHandler"),
					FString::Printf(TEXT("VAT notify '%s' has no handler on this role."), *Tag.ToString()),
					Role, Context.SystemsConfiguration, TEXT("SystemFragments"),
					TEXT("Add a handler if behavior depends on the event."));
			}
		}
	}

	void ValidateAbilityRole(const FFluxPrimeResolvedProfile& Context, const EFluxPrimeValidationRole Role,
		const FFluxPrimeGlobalRegistry& Registry, FFluxPrimeValidationReport& Report)
	{
		const TArray<FInstancedStruct>* Systems = GetSystemFragments(Context);
		if (!Systems || !Context.EntityCatalog) return;

		bool bHasAbilitySystem = false;
		bool bHasNotifyAbilityHandler = false;
		TMap<FGameplayTag, int32> FragmentCounts;

		for (const FInstancedStruct& Fragment : *Systems)
		{
			if (!IsSystemActiveForRole(Fragment, Role)) continue;

			const FFluxPrimeCrowdsAbilitySystem* AbilitySystem = Fragment.GetPtr<FFluxPrimeCrowdsAbilitySystem>();
			if (AbilitySystem)
			{
				bHasAbilitySystem = true;
				for (const FInstancedStruct& AbilityFragment : AbilitySystem->GetAbilityFragments())
				{
					FGameplayTag Tag;
					if (const FFluxPrimeCrowdsMeleAbility* Mele = AbilityFragment.GetPtr<FFluxPrimeCrowdsMeleAbility>())
					{
						Tag = Mele->Identity;
					}
					else if (const FFluxPrimeCrowdsProjectileAbility* Projectile =
						AbilityFragment.GetPtr<FFluxPrimeCrowdsProjectileAbility>())
					{
						Tag = Projectile->Identity;
					}
					else
					{
						continue;
					}

					if (!Tag.IsValid())
					{
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Ability.EmptyFragmentIdentity"),
							FString::Printf(TEXT("%s has an empty Identity tag."),
								*AbilityFragment.GetScriptStruct()->GetName()),
							Role, Context.SystemsConfiguration, TEXT("SystemFragments"),
							TEXT("Assign the ability identity this executor handles."));
						continue;
					}

					FragmentCounts.FindOrAdd(Tag) += 1;
				}
			}

			const FFluxPrimeCrwodsAnimationNotifySystem* NotifySystem =
				Fragment.GetPtr<FFluxPrimeCrwodsAnimationNotifySystem>();
			if (!NotifySystem) continue;

			for (const FInstancedStruct& NotifyFragment : NotifySystem->GetNotifyFragments())
			{
				if (NotifyFragment.GetPtr<FFluxPrimeCrowdsNotifyAbility>())
				{
					bHasNotifyAbilityHandler = true;
				}
			}
		}

		for (const TPair<FGameplayTag, int32>& Pair : FragmentCounts)
		{
			if (Pair.Value <= 1) continue;
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Ability.AmbiguousTag"),
				FString::Printf(TEXT("%d ability fragments share identity '%s'; the first match always wins."),
					Pair.Value, *Pair.Key.ToString()),
				Role, Context.SystemsConfiguration, TEXT("SystemFragments"),
				TEXT("Keep one executor per ability identity."));
		}

		for (int32 Index = 0; Index < Context.EntityCatalog->ArchetypeEntityCatalog.Num(); ++Index)
		{
			const UFluxPrimeCrowdsIdentity* Identity = Cast<UFluxPrimeCrowdsIdentity>(
				Context.EntityCatalog->ArchetypeEntityCatalog[Index].EntityIdentity);
			if (!Identity || !Identity->AbilityIdentity.IsValid()) continue;

			if (!bHasAbilitySystem)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Ability.NoExecutor"),
					FString::Printf(TEXT("Identity '%s' requests ability '%s' but no ability system runs on this role."),
						*Identity->Identity.ToString(), *Identity->AbilityIdentity.ToString()),
					Role, Identity, TEXT("AbilityIdentity"),
					TEXT("Enable FFluxPrimeCrowdsAbilitySystem on this role."));
				continue;
			}

			const int32* Count = FragmentCounts.Find(Identity->AbilityIdentity);
			if (!Count)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Ability.UnmatchedIdentity"),
					FString::Printf(TEXT("Identity '%s' requests ability '%s' but no melee or projectile fragment handles it."),
						*Identity->Identity.ToString(), *Identity->AbilityIdentity.ToString()),
					Role, Identity, TEXT("AbilityIdentity"),
					TEXT("Add a melee or projectile ability fragment with this identity."));
			}
		}

		if (bHasNotifyAbilityHandler && !bHasAbilitySystem)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Ability.NotifyWithoutSystem"),
				TEXT("A notify handler requests abilities on this role but no ability system processes the request."),
				Role, Context.SystemsConfiguration, TEXT("SystemFragments"),
				TEXT("Enable FFluxPrimeCrowdsAbilitySystem on this role."));
		}

		(void)Registry;
	}

	void ValidateSystemOrderRole(const FFluxPrimeResolvedProfile& Context, const EFluxPrimeValidationRole Role,
		FFluxPrimeValidationReport& Report)
	{
		const TArray<FInstancedStruct>* Systems = GetSystemFragments(Context);
		if (!Systems) return;

		TArray<int32> InterpolationIndices;
		TArray<int32> PrerequisiteIndices;
		TArray<int32> RenderIndices;

		for (int32 Index = 0; Index < Systems->Num(); ++Index)
		{
			const FInstancedStruct& Fragment = (*Systems)[Index];
			if (!IsSystemActiveForRole(Fragment, Role)) continue;

			if (Fragment.GetPtr<FFluxPrimeVisualInterpolationSystem>())
			{
				InterpolationIndices.Add(Index);
			}
			else if (Fragment.GetPtr<FFluxPrimeRenderSystem>())
			{
				RenderIndices.Add(Index);
			}
			else if (Fragment.GetPtr<FFluxPrimeMovementSystem>() ||
				Fragment.GetPtr<FFluxPrimeGroundHeightSystem>() ||
				Fragment.GetPtr<FFluxPrimeRaycastSystem>() ||
				Fragment.GetPtr<FFluxPrimeCrowdsTargetSystem>() ||
				Fragment.GetPtr<FFluxPrimeCrowdsSnapshotSystem>())
			{
				PrerequisiteIndices.Add(Index);
			}
		}

		for (const int32 Interpolation : InterpolationIndices)
		{
			for (const int32 Prerequisite : PrerequisiteIndices)
			{
				if (Prerequisite < Interpolation) continue;
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("SystemOrder.PrerequisiteAfterInterpolation"),
					FString::Printf(TEXT("SystemFragments[%d] must run before FFluxPrimeVisualInterpolationSystem at index %d; ")
						TEXT("interpolation writes the simulation position buffer."),
						Prerequisite, Interpolation),
					Role, Context.SystemsConfiguration,
					FString::Printf(TEXT("SystemFragments[%d]"), Prerequisite),
					TEXT("Move the prerequisite before the interpolation system."));
			}

			for (const int32 Render : RenderIndices)
			{
				if (Render > Interpolation) continue;
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("SystemOrder.RenderBeforeInterpolation"),
					FString::Printf(TEXT("FFluxPrimeRenderSystem at index %d must run after FFluxPrimeVisualInterpolationSystem at index %d."),
						Render, Interpolation),
					Role, Context.SystemsConfiguration,
					FString::Printf(TEXT("SystemFragments[%d]"), Render),
					TEXT("Move the render system after the interpolation system."));
			}
		}
	}

	void ValidateSnapshot(const FFluxPrimeResolvedProfile& Context, FFluxPrimeValidationReport& Report)
	{
		const TArray<FInstancedStruct>* Systems = GetSystemFragments(Context);
		if (!Systems) return;

		for (int32 Index = 0; Index < Systems->Num(); ++Index)
		{
			const FFluxPrimeCrowdsSnapshotSystem* Snapshot = (*Systems)[Index].GetPtr<FFluxPrimeCrowdsSnapshotSystem>();
			if (!Snapshot) continue;

			if (Snapshot->GetMaxBandwidthBuffer() < 1)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Snapshot.ZeroBandwidth"),
					FString::Printf(TEXT("SystemFragments[%d] has MaxBandwidthBuffer %d; the snapshot system writes a staging row before checking the batch limit."),
						Index, Snapshot->GetMaxBandwidthBuffer()),
					EFluxPrimeValidationRole::Any, Context.SystemsConfiguration,
					FString::Printf(TEXT("SystemFragments[%d].MaxBandwidthBuffer"), Index),
					TEXT("Set MaxBandwidthBuffer to at least 1."));
			}
		}
	}

	void ValidateDebug(const FFluxPrimeResolvedProfile& Context, FFluxPrimeValidationReport& Report)
	{
		const UFluxPrimeDebugConfiguration* Debug = Context.DebugConfiguration;
		if (!Debug) return;

		const FFluxPrimeDataConfig& Candidate = Debug->CandidateLocation;
		if (!Candidate.EntityDataTag.IsValid())
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Debug.CandidateLocationTagEmpty"),
				TEXT("The debug observer's CandidateLocation has no tag."),
				EFluxPrimeValidationRole::Any, Debug, TEXT("CandidateLocation"),
				TEXT("Bind CandidateLocation to the location buffer tag."));
			return;
		}

		const FFluxPrimeDataConfigEditor* SchemaEntry = FindSchemaEntry(Context.DataStoreIdentity, Candidate.EntityDataTag);
		if (!SchemaEntry)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Debug.CandidateLocationTagMissing"),
				FString::Printf(TEXT("The debug observer reads tag '%s', which the datastore schema does not declare."),
					*Candidate.EntityDataTag.ToString()),
				EFluxPrimeValidationRole::Any, Debug, TEXT("CandidateLocation"),
				TEXT("Add the tag to the datastore identity."));
			return;
		}

		if (SchemaEntry->StructType != TBaseStructure<FVector>::Get())
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Debug.CandidateLocationType"),
				FString::Printf(TEXT("The debug observer reads tag '%s' as %s, but FVector is required."),
					*Candidate.EntityDataTag.ToString(),
					SchemaEntry->StructType ? *SchemaEntry->StructType->GetName() : TEXT("null")),
				EFluxPrimeValidationRole::Any, Debug, TEXT("CandidateLocation"),
				TEXT("Bind CandidateLocation to an FVector buffer."));
		}
	}
}

FFluxPrimeValidationReport FFluxPrimeValidationService::Validate(const FFluxPrimeResolvedProfile& Context)
{
	FFluxPrimeValidationReport Report;
	Report.ProfileName = Context.ProfileName;
	Report.Append(Context.Diagnostics);

	FFluxPrimeGlobalRegistry Registry;
	Registry.Build(Context.EntityCatalog);

	ValidateCatalog(Context, Context.EntityCatalog, Registry, Report);
	ValidateState(Context, Context.EntityCatalog, Registry, Report);
	ValidateVAT(Context, Context.EntityCatalog, Registry, Report);
	ValidateDatastoreSchema(Context, Report);
	ValidateSnapshot(Context, Report);
	ValidateDebug(Context, Report);

	FFluxPrimeValidationReport Server = ValidateRole(Context, EFluxPrimeValidationRole::Server);
	FFluxPrimeValidationReport Client = ValidateRole(Context, EFluxPrimeValidationRole::Client);

	// Keep one copy of the role-independent findings.
	for (const FFluxPrimeDiagnostic& Diagnostic : Server.Diagnostics)
	{
		if (Diagnostic.Role == EFluxPrimeValidationRole::Server) Report.Add(Diagnostic);
	}
	for (const FFluxPrimeDiagnostic& Diagnostic : Client.Diagnostics)
	{
		if (Diagnostic.Role == EFluxPrimeValidationRole::Client) Report.Add(Diagnostic);
	}

	return Report;
}

FFluxPrimeValidationReport FFluxPrimeValidationService::ValidateRole(const FFluxPrimeResolvedProfile& Context,
	const EFluxPrimeValidationRole Role)
{
	FFluxPrimeValidationReport Report;
	Report.ProfileName = Context.ProfileName;
	Report.Role = Role;

	FFluxPrimeGlobalRegistry Registry;
	Registry.Build(Context.EntityCatalog);

	ValidateDatastoreConsumers(Context, Role, Report);
	ValidateNotifyRole(Context, Role, Registry, Report);
	ValidateAbilityRole(Context, Role, Registry, Report);
	ValidateSystemOrderRole(Context, Role, Report);

	return Report;
}

FFluxPrimeValidationReport FFluxPrimeValidationService::ValidateDraft(const UFluxPrimeCrowdsIdentity* Identity,
	const TSet<FGameplayTag>& KnownStateTags)
{
	FFluxPrimeValidationReport Report;

	if (!Identity)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Draft.NullIdentity"),
			TEXT("The draft has no identity asset."));
		return Report;
	}

	if (Identity->Identity.IsNone())
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Draft.IdentityNameEmpty"),
			TEXT("The draft identity has no Identity name."),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Identity"),
			TEXT("Set a unique Identity name."));
	}

	if (!Identity->StateIdentity)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Draft.StateMissing"),
			TEXT("The draft identity has no StateIdentity."),
			EFluxPrimeValidationRole::Any, Identity, TEXT("StateIdentity"),
			TEXT("Create the draft with a state asset."));
	}
	else
	{
		if (Identity->StateIdentity->StateData.IsEmpty())
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Draft.NoStates"),
				TEXT("The draft state identity has no state entries."),
				EFluxPrimeValidationRole::Any, Identity->StateIdentity, TEXT("StateData"),
				TEXT("Author at least one state."));
		}

		TSet<FGameplayTag> Seen;
		for (const FFluxPrimeStateDataEditor& StateData : Identity->StateIdentity->StateData)
		{
			if (!StateData.IdentityState.IsValid())
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Draft.StateTagEmpty"),
					TEXT("The draft has a state entry with an empty tag."),
					EFluxPrimeValidationRole::Any, Identity->StateIdentity, TEXT("StateData"),
					TEXT("Assign a state tag."));
				continue;
			}

			if (Seen.Contains(StateData.IdentityState))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Draft.StateTagDuplicate"),
					FString::Printf(TEXT("The draft authors state '%s' more than once."),
						*StateData.IdentityState.ToString()),
					EFluxPrimeValidationRole::Any, Identity->StateIdentity, TEXT("StateData"),
					TEXT("Keep one entry per state tag."));
			}
			Seen.Add(StateData.IdentityState);

			if (!KnownStateTags.IsEmpty() && !KnownStateTags.Contains(StateData.IdentityState))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("Draft.StateNotInCatalog"),
					FString::Printf(TEXT("State '%s' is not authored by any existing catalog entry; it becomes a new global state id."),
						*StateData.IdentityState.ToString()),
					EFluxPrimeValidationRole::Any, Identity->StateIdentity, TEXT("StateData"),
					TEXT("Confirm the new state id is intended."));
			}
		}
	}

	if (!Identity->Mesh.IsNull() && Identity->Mesh.ToSoftObjectPath().ResolveObject() == nullptr)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("Draft.MeshUnresolved"),
			TEXT("The draft mesh reference cannot be resolved yet."),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Mesh"),
			TEXT("Assign a mesh before registration."));
	}

	if (Identity->AnimationData.IsNull())
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("Draft.VATMissing"),
			TEXT("The draft has no VAT asset; registration requires one."),
			EFluxPrimeValidationRole::Any, Identity, TEXT("AnimationData"),
			TEXT("Create or assign a VAT asset before registration."));
	}

	if (Identity->Size < 0 || Identity->Size > MaxPoolOrSize)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Draft.SizeRange"),
			FString::Printf(TEXT("The draft size %d is outside 0..%d."), Identity->Size, MaxPoolOrSize),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Size"),
			TEXT("Set Size between 1 and 32767."));
	}

	if (Identity->Health < 0 || Identity->Health > MaxPoolOrSize)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Draft.HealthRange"),
			FString::Printf(TEXT("The draft health %d is outside 0..%d."), Identity->Health, MaxPoolOrSize),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Health"),
			TEXT("Set Health between 1 and 32767."));
	}

	return Report;
}

FFluxPrimeValidationReport FFluxPrimeValidationService::ValidateCandidateCatalog(
	const FFluxPrimeResolvedProfile& Context, const UFluxPrimeEntityCatalogConfiguration* CandidateCatalog)
{
	FFluxPrimeValidationReport Report;
	Report.ProfileName = Context.ProfileName;

	if (!CandidateCatalog)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.Null"),
			TEXT("The candidate catalog is null."));
		return Report;
	}

	FFluxPrimeResolvedProfile CandidateContext = Context;
	CandidateContext.EntityCatalog = const_cast<UFluxPrimeEntityCatalogConfiguration*>(CandidateCatalog);
	return Validate(CandidateContext);
}

FFluxPrimeValidationReport FFluxPrimeValidationService::ValidateCatalogEntry(const FFluxPrimeResolvedProfile& Context,
	const FFluxPrimeArchetypeEntityCatalog& Entry, const int32 CatalogIndex,
	const FFluxPrimeGlobalRegistry& Registry)
{
	FFluxPrimeValidationReport Report;
	Report.ProfileName = Context.ProfileName;

	if (CatalogIndex < 0 || CatalogIndex >= MaxCatalogEntries)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.OrdinalRange"),
			FString::Printf(TEXT("Catalog ordinal %d is outside 0..%d."), CatalogIndex, MaxCatalogEntries - 1),
			EFluxPrimeValidationRole::Any, Context.EntityCatalog, TEXT("ArchetypeEntityCatalog"),
			TEXT("Keep the catalog at or below 128 entries."));
	}

	if (Entry.TotalEntityOnPool < 1 || Entry.TotalEntityOnPool > MaxPoolOrSize)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.PoolRange"),
			FString::Printf(TEXT("Pool capacity %d is outside 1..%d."), Entry.TotalEntityOnPool, MaxPoolOrSize),
			EFluxPrimeValidationRole::Any, Context.EntityCatalog, EntryPath(CatalogIndex) + TEXT(".TotalEntityOnPool"),
			TEXT("Set a pool capacity between 1 and 32767."));
	}

	const UFluxPrimeCrowdsIdentity* Identity = Cast<UFluxPrimeCrowdsIdentity>(Entry.EntityIdentity);
	if (!Identity)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.IdentityClass"),
			TEXT("The candidate entry has no UFluxPrimeCrowdsIdentity."),
			EFluxPrimeValidationRole::Any, Context.EntityCatalog, EntryPath(CatalogIndex) + TEXT(".EntityIdentity"),
			TEXT("Select a crowds identity."));
		return Report;
	}

	if (Identity->Identity.IsNone())
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.IdentityNameEmpty"),
			TEXT("The candidate identity has an empty Identity name."),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Identity"),
			TEXT("Set a unique Identity name."));
	}
	else if (const UFluxPrimeEntityCatalogConfiguration* Catalog = Context.EntityCatalog)
	{
		for (int32 Index = 0; Index < Catalog->ArchetypeEntityCatalog.Num(); ++Index)
		{
			const UFluxPrimeCrowdsIdentity* Existing =
				Cast<UFluxPrimeCrowdsIdentity>(Catalog->ArchetypeEntityCatalog[Index].EntityIdentity);
			if (Existing && Existing->Identity == Identity->Identity)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.IdentityNameDuplicate"),
					FString::Printf(TEXT("Identity name '%s' already exists at catalog index %d."),
						*Identity->Identity.ToString(), Index),
					EFluxPrimeValidationRole::Any, Identity, TEXT("Identity"),
					TEXT("Choose a unique Identity name."));
				break;
			}
		}
	}

	if (!Identity->StateIdentity)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.StateMissing"),
			TEXT("The candidate identity has no StateIdentity."),
			EFluxPrimeValidationRole::Any, Identity, TEXT("StateIdentity"),
			TEXT("Assign a state identity."));
	}

	if (Identity->Mesh.IsNull() ||
		Identity->Mesh.ToSoftObjectPath().ResolveObject() == nullptr && !FPackageName::DoesPackageExist(Identity->Mesh.ToSoftObjectPath().GetLongPackageName()))
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.MeshUnresolved"),
			TEXT("The candidate identity has no resolvable mesh."),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Mesh"),
			TEXT("Assign a static mesh."));
	}

	if (Identity->AnimationData.IsNull() ||
		Identity->AnimationData.ToSoftObjectPath().ResolveObject() == nullptr &&
		!FPackageName::DoesPackageExist(Identity->AnimationData.ToSoftObjectPath().GetLongPackageName()))
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.VATUnresolved"),
			TEXT("The candidate identity has no resolvable VAT asset."),
			EFluxPrimeValidationRole::Any, Identity, TEXT("AnimationData"),
			TEXT("Assign a VAT asset."));
	}

	if (Identity->Size < 1 || Identity->Size > MaxPoolOrSize)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.SizeRange"),
			FString::Printf(TEXT("Size %d is outside 1..%d."), Identity->Size, MaxPoolOrSize),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Size"),
			TEXT("Set Size between 1 and 32767."));
	}

	if (Identity->Health < 1 || Identity->Health > MaxPoolOrSize)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.HealthRange"),
			FString::Printf(TEXT("Health %d is outside 1..%d."), Identity->Health, MaxPoolOrSize),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Health"),
			TEXT("Set Health between 1 and 32767."));
	}

	if (Identity->StateIdentity)
	{
		TSet<FGameplayTag> Authored;
		for (const FFluxPrimeStateDataEditor& StateData : Identity->StateIdentity->StateData)
		{
			if (!StateData.IdentityState.IsValid()) continue;
			if (Authored.Contains(StateData.IdentityState))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.TagDuplicate"),
					FString::Printf(TEXT("State tag '%s' is authored more than once."),
						*StateData.IdentityState.ToString()),
					EFluxPrimeValidationRole::Any, Identity->StateIdentity, TEXT("StateData"),
					TEXT("Keep one entry per state tag."));
			}
			Authored.Add(StateData.IdentityState);
		}
	}

	(void)Registry;
	return Report;
}
