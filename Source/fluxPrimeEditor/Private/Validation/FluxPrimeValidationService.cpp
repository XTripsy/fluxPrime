// Copyright Epic Games, Inc. All Rights Reserved.

#include "Validation/FluxPrimeValidationService.h"

#include "AnimToTextureDataAsset.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Core/FluxPrimeBaseDataModule.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseState.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Generics/Systems/Animation/FluxPrimeBaseAnimationNotifySystem.h"
#include "Generics/Systems/Animation/FluxPrimeNotifyBase.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UnrealType.h"

namespace
{
	constexpr int32 MaxPoolOrSize = 32767;
	constexpr int32 MaxBakedNumFrames = 65535;
	constexpr int32 MaxFrameIndex = MaxBakedNumFrames - 1;
	constexpr int32 MaxReplicatedVariants = 256;
	const FName AnimationSlotName(TEXT("Animation"));
	const FName AbilityExecutorCapability(TEXT("AbilityExecutor"));

	int32 ResolveMaxCatalogEntries(const FFluxPrimeDomainDescriptor* ManagerDescriptor)
	{
		return ManagerDescriptor ? ManagerDescriptor->Limits.MaxCatalogEntries : MaxPoolOrSize;
	}

	struct FFluxPrimeConsumerConfig
	{
		FFluxPrimeDataConfig Config;
		FString Path;
		bool bServer = true;
		bool bClient = true;
		const UObject* Owner = nullptr;
	};

	void AddUniqueConsumer(TArray<FFluxPrimeConsumerConfig>& Out, FFluxPrimeConsumerConfig Candidate)
	{
		for (FFluxPrimeConsumerConfig& Existing : Out)
		{
			if (Existing.Owner == Candidate.Owner &&
				Existing.Path == Candidate.Path &&
				Existing.Config.EntityDataTag == Candidate.Config.EntityDataTag &&
				Existing.Config.ExpectedStructType == Candidate.Config.ExpectedStructType)
			{
				Existing.bServer |= Candidate.bServer;
				Existing.bClient |= Candidate.bClient;
				return;
			}
		}

		Out.Add(MoveTemp(Candidate));
	}

	void AppendDeclaredConsumers(const TArray<FFluxPrimeDataConsumer>& DeclaredConsumers,
		const FString& BasePath, const UObject* DefaultOwner, TArray<FFluxPrimeConsumerConfig>& Out)
	{
		for (const FFluxPrimeDataConsumer& Declared : DeclaredConsumers)
		{
			FFluxPrimeConsumerConfig Consumer;
			Consumer.Config = Declared.Config;
			if (Declared.Field.IsEmpty())
			{
				Consumer.Path = BasePath;
			}
			else if (!BasePath.IsEmpty() && !Declared.Field.StartsWith(BasePath))
			{
				Consumer.Path = FString::Printf(TEXT("%s.%s"), *BasePath, *Declared.Field);
			}
			else
			{
				Consumer.Path = Declared.Field;
			}
			Consumer.bServer = Declared.bServer;
			Consumer.bClient = Declared.bClient;
			Consumer.Owner = Declared.Owner.IsValid() ? Declared.Owner.ResolveObject() : nullptr;
			if (!Consumer.Owner)
			{
				Consumer.Owner = DefaultOwner;
			}
			AddUniqueConsumer(Out, MoveTemp(Consumer));
		}
	}

	bool DoesSoftReferenceResolve(const FSoftObjectPath& Path, UObject*& OutObject)
	{
		OutObject = nullptr;
		if (!Path.IsValid()) return false;

		OutObject = Path.ResolveObject();
		if (OutObject) return true;

		return FPackageName::DoesPackageExist(Path.GetLongPackageName());
	}

	void AppendCapabilityDiagnostics(const TArray<FFluxPrimeConfigDiagnostic>& Sources,
		FFluxPrimeValidationReport& Report, const FString& FieldPrefix = FString())
	{
		for (const FFluxPrimeConfigDiagnostic& Source : Sources)
		{
			FFluxPrimeDiagnostic Diagnostic;
			switch (Source.Severity)
			{
			case EFluxPrimeConfigSeverity::Error: Diagnostic.Severity = EFluxPrimeDiagnosticSeverity::Error; break;
			case EFluxPrimeConfigSeverity::Warning: Diagnostic.Severity = EFluxPrimeDiagnosticSeverity::Warning; break;
			default: Diagnostic.Severity = EFluxPrimeDiagnosticSeverity::Info; break;
			}
			switch (Source.Role)
			{
			case EFluxPrimeConfigRole::Server: Diagnostic.Role = EFluxPrimeValidationRole::Server; break;
			case EFluxPrimeConfigRole::Client: Diagnostic.Role = EFluxPrimeValidationRole::Client; break;
			default: Diagnostic.Role = EFluxPrimeValidationRole::Any; break;
			}
			Diagnostic.Code = Source.Code;
			Diagnostic.Asset = TSoftObjectPtr<UObject>(Source.Asset);
			if (!FieldPrefix.IsEmpty() && !Source.Field.IsEmpty() && !Source.Field.StartsWith(FieldPrefix))
			{
				Diagnostic.Field = FString::Printf(TEXT("%s.%s"), *FieldPrefix, *Source.Field);
			}
			else
			{
				Diagnostic.Field = Source.Field;
			}
			Diagnostic.Message = Source.Message;
			Diagnostic.Correction = Source.Correction;
			Report.Add(MoveTemp(Diagnostic));
		}
	}

	FFluxPrimeConfigurationView MakeConfigurationView(const FFluxPrimeResolvedProfile& Context,
		const UFluxPrimeEntityCatalogConfiguration* Catalog, const FFluxPrimeGlobalRegistry* Registry,
		const FName Domain, const EFluxPrimeConfigRole Role = EFluxPrimeConfigRole::Any,
		const FFluxPrimeCatalogCandidate* Candidate = nullptr)
	{
		FFluxPrimeConfigurationView View;
		View.ManagerConfiguration = Context.ManagerConfiguration;
		View.SystemsConfiguration = Context.SystemsConfiguration;
		View.DataStoreConfiguration = Context.DataStoreIdentity;
		View.EntityCatalog = Catalog;
		View.DebugConfiguration = Context.DebugConfiguration;
		View.Domain = Domain;
		View.Role = Role;
		if (Registry)
		{
			View.GlobalTags.StateTags = Registry->StateTags;
			View.GlobalTags.NotifyTags = Registry->NotifyTags;
			for (int32 TagIndex = 0; TagIndex < Registry->StateTags.Num(); ++TagIndex)
			{
				View.GlobalTags.StateTagIds.Add(Registry->StateTags[TagIndex], TagIndex);
			}
		}
		View.Candidate = Candidate;
		return View;
	}

	FName ResolveManagerDomain(const UFluxPrimeModuleConfiguration* Manager)
	{
		if (!Manager) return NAME_None;
		for (const FInstancedStruct& Fragment : Manager->ModuleFragments)
		{
			if (const FFluxPrimeBaseModule* Module = Fragment.GetPtr<FFluxPrimeBaseModule>())
			{
				const FName Domain = Module->GetDomainName();
				if (!Domain.IsNone()) return Domain;
			}
		}
		return NAME_None;
	}

	bool FindAnimationReference(const UFluxPrimeBaseEntityConfiguration* Identity, FFluxPrimeConfigReference& OutRef)
	{
		if (!Identity) return false;
		TArray<FFluxPrimeConfigReference> References;
		Identity->GetConfigurationReferences(References);
		for (const FFluxPrimeConfigReference& Ref : References)
		{
			if (Ref.Slot == AnimationSlotName || Ref.ExpectedClass == FSoftClassPath(UFluxPrimeAnimationData::StaticClass()))
			{
				OutRef = Ref;
				return true;
			}
		}
		return false;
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
				// Tiered optional PlaybackRows (Profiles A/B/C) are validated by ValidatePlaybackSchema.
				if (StructProperty->Struct == FFluxPrimeAnimationRowConfig::StaticStruct())
				{
					continue;
				}

				if (StructProperty->Struct == FFluxPrimeDataConfig::StaticStruct())
				{
					if (const FFluxPrimeDataConfig* Value = StructProperty->ContainerPtrToValuePtr<FFluxPrimeDataConfig>(Data))
					{
						FFluxPrimeConsumerConfig Consumer;
						Consumer.Config = *Value;
						Consumer.Path = PropertyPath;
						Consumer.bServer = bServer;
						Consumer.bClient = bClient;
						Consumer.Owner = Owner;

						AddUniqueConsumer(Out, MoveTemp(Consumer));
					}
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

			// Tiered optional PlaybackRows (Profiles A/B/C) are validated by ValidatePlaybackSchema.
			if (InnerStruct->Struct == FFluxPrimeAnimationRowConfig::StaticStruct())
			{
				continue;
			}

			FScriptArrayHelper Helper(ArrayProperty, ArrayProperty->ContainerPtrToValuePtr<void>(Data));
			for (int32 Index = 0; Index < Helper.Num(); ++Index)
			{
				const FString ElementPath = FString::Printf(TEXT("%s[%d]"), *PropertyPath, Index);
				void* Element = Helper.GetRawPtr(Index);

				if (InnerStruct->Struct == FFluxPrimeDataConfig::StaticStruct())
				{
					if (const FFluxPrimeDataConfig* Value = static_cast<const FFluxPrimeDataConfig*>(Element))
					{
						FFluxPrimeConsumerConfig Consumer;
						Consumer.Config = *Value;
						Consumer.Path = ElementPath;
						Consumer.bServer = bServer;
						Consumer.bClient = bClient;
						Consumer.Owner = Owner;

						AddUniqueConsumer(Out, MoveTemp(Consumer));
					}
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
			const FFluxPrimeBaseModule* BaseModule = Fragment.GetPtr<FFluxPrimeBaseModule>();
			if (!BaseModule) continue;

			if (BaseModule->GetModuleRole() == EFluxPrimeModuleRole::Data)
			{
				const FString DataModulePath(TEXT("ModuleFragments[Data]"));
				CollectDataConfigsFromStruct(Fragment.GetScriptStruct(), Fragment.GetMemory(),
					DataModulePath, true, true, Manager, Out, 0);
				if (const FFluxPrimeBaseDataModule* DataModule = Fragment.GetPtr<FFluxPrimeBaseDataModule>())
				{
					TArray<FFluxPrimeDataConsumer> DeclaredConsumers;
					DataModule->GetDataConsumers(DeclaredConsumers);
					AppendDeclaredConsumers(DeclaredConsumers, DataModulePath, Manager, Out);
				}
				continue;
			}

			if (BaseModule->GetModuleRole() == EFluxPrimeModuleRole::Spawner)
			{
				CollectDataConfigsFromStruct(Fragment.GetScriptStruct(), Fragment.GetMemory(),
					TEXT("ModuleFragments[Spawner]"), true, false, Manager, Out, 0);
				continue;
			}

			const UFluxPrimeSystemsConfiguration* SystemsConfig = BaseModule->GetSystemsConfiguration();
			if (!SystemsConfig) continue;

			const TArray<FInstancedStruct>& Systems = SystemsConfig->SystemFragments;
			for (int32 Index = 0; Index < Systems.Num(); ++Index)
			{
				const FFluxPrimeBaseSystem* Base = Systems[Index].GetPtr<FFluxPrimeBaseSystem>();
				if (!Base) continue;

				const FString SystemPath = FString::Printf(TEXT("SystemFragments[%d]"), Index);
				CollectDataConfigsFromStruct(Systems[Index].GetScriptStruct(), Systems[Index].GetMemory(),
					SystemPath, Base->AvailableOnLocalServer, Base->AvailableOnLocalClient, SystemsConfig, Out, 0);

				TArray<FFluxPrimeDataConsumer> DeclaredConsumers;
				Base->GetDataConsumers(DeclaredConsumers);
				AppendDeclaredConsumers(DeclaredConsumers, SystemPath, SystemsConfig, Out);
			}
		}
	}

	FString EntryPath(const int32 Index)
	{
		return FString::Printf(TEXT("ArchetypeEntityCatalog[%d]"), Index);
	}

	const UFluxPrimeAnimationData* ResolveAnimationData(const UFluxPrimeBaseEntityConfiguration* Identity)
	{
		FFluxPrimeConfigReference AnimRef;
		if (!FindAnimationReference(Identity, AnimRef) || !AnimRef.Asset.IsValid()) return nullptr;
		return Cast<UFluxPrimeAnimationData>(AnimRef.Asset.TryLoad());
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

	FFluxPrimeGlobalTagSnapshot Tags;
	for (const FFluxPrimeArchetypeEntityCatalog& Entry : Catalog->ArchetypeEntityCatalog)
	{
		if (Entry.EntityIdentity)
		{
			Entry.EntityIdentity->GetGlobalTags(Tags);
			if (const UFluxPrimeAnimationData* AnimationData = ResolveAnimationData(Entry.EntityIdentity))
			{
				for (int32 DefIndex = 0; DefIndex < AnimationData->DataAnimations.Num(); ++DefIndex)
				{
					const TConstArrayView<FFluxPrimeAnimationVariant> Variants =
						UFluxPrimeAnimationData::GetEffectiveVariants(AnimationData->DataAnimations[DefIndex]);
					for (int32 VarIndex = 0; VarIndex < Variants.Num(); ++VarIndex)
					{
						for (int32 NotifyIndex = 0; NotifyIndex < Variants[VarIndex].Notifies.Num(); ++NotifyIndex)
						{
							RegisterNotify(Variants[VarIndex].Notifies[NotifyIndex].AnimationNotifyTag);
						}
					}
				}
			}
		}
	}
	for (const FGameplayTag Tag : Tags.StateTags)
	{
		RegisterState(Tag);
	}
	for (const FGameplayTag Tag : Tags.NotifyTags)
	{
		RegisterNotify(Tag);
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

		const FName ManagerDomain = ResolveManagerDomain(Context.ManagerConfiguration);
		const FFluxPrimeDomainDescriptor* ManagerDescriptor = !ManagerDomain.IsNone()
			? FFluxPrimeStateMachineRegistry::Get().FindDomain(ManagerDomain)
			: nullptr;
		const int32 MaxCatalogEntries = ResolveMaxCatalogEntries(ManagerDescriptor);

		if (Entries.Num() > MaxCatalogEntries)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.TooManyEntries"),
				FString::Printf(TEXT("The catalog has %d entries; the limit is %d."),
					Entries.Num(), MaxCatalogEntries),
				EFluxPrimeValidationRole::Any, Catalog, TEXT("ArchetypeEntityCatalog"),
				FString::Printf(TEXT("Split the catalog or remove entries so the ordinal stays within 0..%d."),
					FMath::Max(0, MaxCatalogEntries - 1)));
		}

		TSet<FName> IdentityNames;

		UClass* RequiredIdentityClass = (ManagerDescriptor && !ManagerDescriptor->bAcceptsNeutralIdentity &&
			ManagerDescriptor->GetDefaultIdentityClass)
			? ManagerDescriptor->GetDefaultIdentityClass()
			: nullptr;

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

			const UFluxPrimeBaseEntityConfiguration* BaseIdentity = Entry.EntityIdentity;
			if (!BaseIdentity)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.NullIdentity"),
					FString::Printf(TEXT("Catalog entry %d has no identity."), Index),
					EFluxPrimeValidationRole::Any, Catalog, Path + TEXT(".EntityIdentity"),
					TEXT("Assign an entity identity."));
				continue;
			}

			if (RequiredIdentityClass && !BaseIdentity->IsA(RequiredIdentityClass))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.IdentityClass"),
					FString::Printf(TEXT("Catalog entry %d holds %s; the %s manager requires %s."),
						Index, *BaseIdentity->GetClass()->GetName(), *ManagerDomain.ToString(),
						*RequiredIdentityClass->GetName()),
					EFluxPrimeValidationRole::Any, Catalog, Path + TEXT(".EntityIdentity"),
					FString::Printf(TEXT("Replace the entry with a %s."), *RequiredIdentityClass->GetName()));
				continue;
			}

			FFluxPrimeCatalogCandidate Candidate;
			Candidate.Identity = BaseIdentity;
			Candidate.Ordinal = Index;
			Candidate.PoolCapacity = Entry.TotalEntityOnPool;
			Candidate.SourceCatalog = FSoftObjectPath(Catalog);
			Candidate.IdentityOwner = FSoftObjectPath(BaseIdentity);
			Candidate.FieldPrefix = Path;
			const FFluxPrimeConfigurationView View = MakeConfigurationView(Context, Catalog, &Registry,
				BaseIdentity->GetDomainName(), EFluxPrimeConfigRole::Any, &Candidate);
			TArray<FFluxPrimeConfigDiagnostic> EntityDiagnostics;
			BaseIdentity->ValidateConfiguration(View, EFluxPrimeValidationPass::CatalogEntry, EntityDiagnostics);
			AppendCapabilityDiagnostics(EntityDiagnostics, Report);

			if (BaseIdentity->Identity.IsNone())
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.IdentityNameEmpty"),
					FString::Printf(TEXT("Catalog entry %d has an empty Identity name."), Index),
					EFluxPrimeValidationRole::Any, BaseIdentity, TEXT("Identity"),
					TEXT("Set a unique Identity name."));
			}
			else if (IdentityNames.Contains(BaseIdentity->Identity))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.IdentityNameDuplicate"),
					FString::Printf(TEXT("Catalog entry %d repeats identity name '%s'."),
						Index, *BaseIdentity->Identity.ToString()),
					EFluxPrimeValidationRole::Any, BaseIdentity, TEXT("Identity"),
					TEXT("Give each archetype a unique Identity name."));
			}
			else
			{
				IdentityNames.Add(BaseIdentity->Identity);
			}

			// The datastore is bound per catalog entry, not on the entity identity.
			if (Entry.DataStoreIdentity && Context.DataStoreIdentity &&
				Entry.DataStoreIdentity != Context.DataStoreIdentity)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.DataStoreMismatch"),
					FString::Printf(TEXT("Catalog entry %d references datastore '%s', which differs from the profile's '%s'."),
						Index, *Entry.DataStoreIdentity->GetName(), *Context.DataStoreIdentity->GetName()),
					EFluxPrimeValidationRole::Any, Catalog, Path + TEXT(".DataStoreIdentity"),
					TEXT("Align the entry's datastore with the profile's datastore configuration."));
			}

			if (!BaseIdentity->StateIdentity)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.StateMissing"),
					FString::Printf(TEXT("Identity '%s' has no StateIdentity."), *BaseIdentity->Identity.ToString()),
					EFluxPrimeValidationRole::Any, BaseIdentity, TEXT("StateIdentity"),
					TEXT("Assign a state identity that declares the archetype's states."));
			}
			else
			{
				const UFluxPrimeStateConfiguration* StateConfig = BaseIdentity->StateIdentity;
				for (int32 StateIdx = 0; StateIdx < StateConfig->StateData.Num(); ++StateIdx)
				{
					const FFluxPrimeStateDataEditor& StateData = StateConfig->StateData[StateIdx];
					const FString StateField = FString::Printf(TEXT("StateData[%d].State"), StateIdx);
					if (!StateData.State.IsValid() ||
						!FFluxPrimeStateMachineRegistry::Get().FindState(StateData.State.GetScriptStruct()))
					{
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.UnregisteredStateFragment"),
							FString::Printf(TEXT("%s (%s) is not registered in FFluxPrimeStateMachineRegistry."),
								*StateField,
								StateData.State.GetScriptStruct() ? *StateData.State.GetScriptStruct()->GetName() : TEXT("null")),
							EFluxPrimeValidationRole::Any, StateConfig, StateField,
							TEXT("Replace with a registered state fragment."));
					}
					else if (const FFluxPrimeBaseState* State = StateData.State.GetPtr<FFluxPrimeBaseState>())
					{
						TArray<FFluxPrimeConfigDiagnostic> StateDiagnostics;
						State->ValidateConfiguration(View, StateDiagnostics);
						AppendCapabilityDiagnostics(StateDiagnostics, Report, StateField);
					}

					const FFluxPrimeBaseStateTransition* Transition =
						StateData.Transition.GetPtr<FFluxPrimeBaseStateTransition>();
					if (!Transition) continue;

					// The wrapper owns the condition fragments; the registration hooks live on each fragment.
					const FString TransitionField = FString::Printf(TEXT("StateData[%d].Transition"), StateIdx);
					const TArray<FFluxPrimeTransitionFragment>& Fragments = Transition->GetTransitionFragments();
					for (int32 FragmentIdx = 0; FragmentIdx < Fragments.Num(); ++FragmentIdx)
					{
						const FInstancedStruct& Condition = Fragments[FragmentIdx].TransitionFragment;
						const FString Field = FString::Printf(TEXT("%s.TransitionFragment"), *TransitionField);
						if (!Condition.IsValid() ||
							!FFluxPrimeStateMachineRegistry::Get().FindTransition(Condition.GetScriptStruct()))
						{
							Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.UnregisteredTransitionFragment"),
								FString::Printf(TEXT("Fragment %d of StateData[%d].Transition (%s) is not registered in FFluxPrimeStateMachineRegistry."),
									FragmentIdx, StateIdx,
									Condition.GetScriptStruct() ? *Condition.GetScriptStruct()->GetName() : TEXT("null")),
								EFluxPrimeValidationRole::Any, StateConfig, Field,
								TEXT("Replace with a registered transition fragment."));
						}
						else if (const FFluxPrimeBaseTransition* BaseTransition =
							Condition.GetPtr<FFluxPrimeBaseTransition>())
						{
							TArray<FFluxPrimeConfigDiagnostic> TransDiagnostics;
							BaseTransition->ValidateConfiguration(View, TransDiagnostics);
							AppendCapabilityDiagnostics(TransDiagnostics, Report, Field);
						}
					}
				}
			}

			UObject* ResolvedMesh = nullptr;
			if (BaseIdentity->Mesh.IsNull() || !DoesSoftReferenceResolve(BaseIdentity->Mesh.ToSoftObjectPath(), ResolvedMesh))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.MeshUnresolved"),
					FString::Printf(TEXT("Identity '%s' has no resolvable mesh."), *BaseIdentity->Identity.ToString()),
					EFluxPrimeValidationRole::Any, BaseIdentity, TEXT("Mesh"),
					TEXT("Assign a static mesh that exists on disk."));
			}

			FFluxPrimeConfigReference AnimRef;
			if (FindAnimationReference(BaseIdentity, AnimRef) && AnimRef.bRequiredForRegistration)
			{
				UObject* ResolvedAnimation = nullptr;
				if (!AnimRef.Asset.IsValid() || !DoesSoftReferenceResolve(AnimRef.Asset, ResolvedAnimation))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.VATUnresolved"),
						FString::Printf(TEXT("Identity '%s' has no resolvable VAT animation asset."),
							*BaseIdentity->Identity.ToString()),
						EFluxPrimeValidationRole::Any, BaseIdentity, TEXT("AnimationData"),
						TEXT("Assign a UFluxPrimeAnimationData asset."));
				}
			}

			if (BaseIdentity->Size.Min > BaseIdentity->Size.Max
				|| BaseIdentity->Size.Min < 1
				|| BaseIdentity->Size.Max > MaxPoolOrSize)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.SizeRange"),
					FString::Printf(TEXT("Identity '%s' has size range [%d..%d]; the int16 size buffer requires 1 <= Min <= Max <= %d."),
						*BaseIdentity->Identity.ToString(), BaseIdentity->Size.Min, BaseIdentity->Size.Max, MaxPoolOrSize),
					EFluxPrimeValidationRole::Any, BaseIdentity, TEXT("Size"),
					TEXT("Set Size Min <= Max between 1 and 32767."));
			}

			(void)Registry;
		}
	}

	void ValidateDomains(const FFluxPrimeResolvedProfile& Context, const UFluxPrimeEntityCatalogConfiguration* Catalog,
		const FFluxPrimeGlobalRegistry& Registry, FFluxPrimeValidationReport& Report)
	{
		TSet<FName> Domains;
		const FName ManagerDomain = ResolveManagerDomain(Context.ManagerConfiguration);
		if (!ManagerDomain.IsNone()) Domains.Add(ManagerDomain);

		if (Catalog)
		{
			for (const FFluxPrimeArchetypeEntityCatalog& Entry : Catalog->ArchetypeEntityCatalog)
			{
				if (Entry.EntityIdentity && !Entry.EntityIdentity->GetDomainName().IsNone())
				{
					Domains.Add(Entry.EntityIdentity->GetDomainName());
				}
			}
		}

		const FFluxPrimeStateMachineRegistry& MachineRegistry = FFluxPrimeStateMachineRegistry::Get();
		for (const FName Domain : Domains)
		{
			const FFluxPrimeDomainDescriptor* Descriptor = MachineRegistry.FindDomain(Domain);
			if (!Descriptor || !Descriptor->Validate) continue;

			const FFluxPrimeConfigurationView View = MakeConfigurationView(Context, Catalog, &Registry, Domain);
			TArray<FFluxPrimeConfigDiagnostic> DomainDiagnostics;
			Descriptor->Validate(View, EFluxPrimeValidationPass::Configuration, DomainDiagnostics);
			AppendCapabilityDiagnostics(DomainDiagnostics, Report);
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

		const FFluxPrimeStateMachineRegistry& MachineRegistry = FFluxPrimeStateMachineRegistry::Get();

		for (int32 Index = 0; Index < Catalog->ArchetypeEntityCatalog.Num(); ++Index)
		{
			const FFluxPrimeArchetypeEntityCatalog& Entry = Catalog->ArchetypeEntityCatalog[Index];
			const UFluxPrimeBaseEntityConfiguration* Identity = Entry.EntityIdentity;
			if (!Identity || !Identity->StateIdentity) continue;

			const FName Domain = Identity->GetDomainName();
			const TArray<UScriptStruct*> AllowedTransitionWrappers =
				MachineRegistry.GetRegisteredTransitionWrapperStructs(Domain);
			const TArray<UScriptStruct*> AllowedTransitions =
				MachineRegistry.GetRegisteredTransitionStructs(Domain);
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
						TEXT("Assign a registered state fragment."));
				}
				else if (!MachineRegistry.IsStateRegistered(Domain, StateStruct))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.UnsupportedState"),
						FString::Printf(TEXT("Archetype %d state '%s' uses %s, which the %s state machine does not register."),
							Index, *StateData.IdentityState.ToString(), *StateStruct->GetName(),
							Domain.IsNone() ? TEXT("framework") : *Domain.ToString()),
						EFluxPrimeValidationRole::Any, StateIdentity, Field + TEXT(".State"),
						TEXT("Use a state fragment registered for this domain."));
				}

				const UScriptStruct* TransitionStruct = StateData.Transition.GetScriptStruct();
				if (TransitionStruct && !AllowedTransitionWrappers.Contains(TransitionStruct))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.UnsupportedTransition"),
						FString::Printf(TEXT("Archetype %d state '%s' uses transition type %s, which is not registered for this domain."),
							Index, *StateData.IdentityState.ToString(), *TransitionStruct->GetName()),
						EFluxPrimeValidationRole::Any, StateIdentity, Field + TEXT(".Transition"),
						TEXT("Use a transition wrapper registered for this domain."));
				}
				else if (const FFluxPrimeBaseStateTransition* Transition =
					StateData.Transition.GetPtr<FFluxPrimeBaseStateTransition>())
				{
					const FString TransitionField = Field + TEXT(".Transition");
					const bool bDomainReportedAbilityTransition = Report.Diagnostics.ContainsByPredicate(
						[StateIdentity, &TransitionField](const FFluxPrimeDiagnostic& D)
						{
							return D.Code == TEXT("State.AbilityTransitionUnsupported") &&
								D.Asset.Get() == StateIdentity &&
								D.Field == TransitionField;
						});

					for (const FFluxPrimeTransitionFragment& Fragment : Transition->GetTransitionFragments())
					{
						const UScriptStruct* FragmentStruct = Fragment.TransitionFragment.GetScriptStruct();
						if (!FragmentStruct)
						{
							Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.EmptyTransitionFragment"),
								FString::Printf(TEXT("Archetype %d state '%s' has an empty transition fragment."),
									Index, *StateData.IdentityState.ToString()),
								EFluxPrimeValidationRole::Any, StateIdentity, TransitionField,
								TEXT("Assign a registered transition fragment, or remove the entry."));
							continue;
						}

						if (!AllowedTransitions.Contains(FragmentStruct))
						{
							if (!bDomainReportedAbilityTransition)
							{
								Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.UnsupportedTransitionFragment"),
									FString::Printf(TEXT("Archetype %d state '%s' uses transition fragment %s, which is not registered for this domain."),
										Index, *StateData.IdentityState.ToString(), *FragmentStruct->GetName()),
									EFluxPrimeValidationRole::Any, StateIdentity, TransitionField,
									TEXT("Use a transition fragment registered for this domain."));
							}
						}

						if (!Fragment.FromStateTag.IsValid() || !Registry.HasState(Fragment.FromStateTag))
						{
							Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.TransitionFromUnregistered"),
								FString::Printf(TEXT("Archetype %d transition source '%s' is empty or not in the global state table."),
									Index, *Fragment.FromStateTag.ToString()),
								EFluxPrimeValidationRole::Any, StateIdentity, TransitionField,
								TEXT("Author the source state in some archetype's state identity."));
						}

						if (!Fragment.ToStateTag.IsValid() || !Registry.HasState(Fragment.ToStateTag))
						{
							Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("State.TransitionToUnregistered"),
								FString::Printf(TEXT("Archetype %d transition destination '%s' is empty or not in the global state table."),
									Index, *Fragment.ToStateTag.ToString()),
								EFluxPrimeValidationRole::Any, StateIdentity, TransitionField,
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
						const FFluxPrimeBaseStateTransition* Transition =
							StateData.Transition.GetPtr<FFluxPrimeBaseStateTransition>();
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

	struct FFluxPrimeValidationNotifyRoles
	{
		TSet<FGameplayTag> GameplayTags;
		TSet<FGameplayTag> CosmeticTags;
		TSet<FGameplayTag> ConflictTags;
		bool bHasAnyClassifiedHandlers = false;

		void Collect(const TArray<FInstancedStruct>* Systems)
		{
			GameplayTags.Reset();
			CosmeticTags.Reset();
			ConflictTags.Reset();
			bHasAnyClassifiedHandlers = false;
			if (!Systems) return;

			for (const FInstancedStruct& Fragment : *Systems)
			{
				const FFluxPrimeBaseSystem* Base = Fragment.GetPtr<FFluxPrimeBaseSystem>();
				if (!Base) continue;

				FFluxPrimeSystemFacts Facts;
				Base->GetConfigurationFacts(Facts);

				for (const FFluxPrimeTagFact& Fact : Facts.GameplayNotifyTags)
				{
					if (Fact.Tag.IsValid() && Fact.Role != EFluxPrimeConfigRole::Client)
					{
						GameplayTags.Add(Fact.Tag);
						bHasAnyClassifiedHandlers = true;
					}
				}
				for (const FFluxPrimeTagFact& Fact : Facts.CosmeticNotifyTags)
				{
					if (!Fact.Tag.IsValid()) continue;
					CosmeticTags.Add(Fact.Tag);
					bHasAnyClassifiedHandlers = true;
					if (GameplayTags.Contains(Fact.Tag))
					{
						ConflictTags.Add(Fact.Tag);
					}
				}
			}
			for (const FGameplayTag& Tag : GameplayTags)
			{
				if (CosmeticTags.Contains(Tag))
				{
					ConflictTags.Add(Tag);
				}
			}
		}

		bool IsGameplay(const FGameplayTag Tag) const
		{
			return GameplayTags.Contains(Tag) && !ConflictTags.Contains(Tag);
		}

		EFluxPrimeAnimationAuthorityPolicy ClassifyDefinition(
			const UFluxPrimeAnimationData* AnimationData,
			const FFluxPrimeAnimationDefinition& Definition,
			const FString& DefField,
			const TConstArrayView<FFluxPrimeAnimationVariant> Variants,
			const bool bStrictPolicy,
			FFluxPrimeValidationReport& Report) const
		{
			using EPolicy = EFluxPrimeAnimationAuthorityPolicy;
			bool bHasConflict = false;
			bool bHasUnknown = false;
			bool bHasMismatch = false;
			TArray<FGameplayTag> RequiredGameplay;

			for (int32 VariantIndex = 0; VariantIndex < Variants.Num(); ++VariantIndex)
			{
				const FFluxPrimeAnimationVariant& Variant = Variants[VariantIndex];
				const FString VariantField = FString::Printf(TEXT("%s.Variants[%d]"), *DefField, VariantIndex);
				TArray<FGameplayTag> VariantGameplay;

				for (int32 NotifyIndex = 0; NotifyIndex < Variant.Notifies.Num(); ++NotifyIndex)
				{
					const FGameplayTag Tag = Variant.Notifies[NotifyIndex].AnimationNotifyTag;
					if (!Tag.IsValid()) continue;

					const FString NotifyField = FString::Printf(TEXT("%s.Notifies[%d]"), *VariantField, NotifyIndex);
					if (ConflictTags.Contains(Tag))
					{
						bHasConflict = true;
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.NotifyRoleConflict"),
							FString::Printf(TEXT("VAT %s state '%s' notify '%s' is classified as both Gameplay and Cosmetic."),
								*AnimationData->GetName(), *Definition.StateTag.ToString(), *Tag.ToString()),
							EFluxPrimeValidationRole::Any, AnimationData, NotifyField,
							TEXT("Give gameplay and cosmetic handlers distinct notify tags."));
						continue;
					}

					if (CosmeticTags.Contains(Tag))
					{
						continue;
					}

					if (GameplayTags.Contains(Tag))
					{
						VariantGameplay.Add(Tag);
						continue;
					}

					bHasUnknown = true;
					if (bStrictPolicy)
					{
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.NotifyRoleUnknown"),
							FString::Printf(TEXT("VAT %s state '%s' notify '%s' has no classified Gameplay or Cosmetic handler."),
								*AnimationData->GetName(), *Definition.StateTag.ToString(), *Tag.ToString()),
							EFluxPrimeValidationRole::Any, AnimationData, NotifyField,
							TEXT("Register a notify handler that reports Gameplay or Cosmetic authority policy."));
					}
				}

				if (VariantIndex == 0)
				{
					RequiredGameplay = MoveTemp(VariantGameplay);
				}
				else if (VariantGameplay != RequiredGameplay)
				{
					bHasMismatch = true;
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.GameplayEventMismatch"),
						FString::Printf(TEXT("VAT %s state '%s' variant %d does not match variant 0's gameplay notify coverage/order."),
							*AnimationData->GetName(), *Definition.StateTag.ToString(), VariantIndex),
						EFluxPrimeValidationRole::Any, AnimationData, VariantField,
						TEXT("Author the same ordered sequence of gameplay notify tags across every variant of the state."));
				}
			}

			if (bHasConflict || bHasUnknown || bHasMismatch)
			{
				return EPolicy::Unknown;
			}
			return RequiredGameplay.IsEmpty() ? EPolicy::Cosmetic : EPolicy::Gameplay;
		}
	};

	struct FFluxPrimePlaybackProfileRequirements
	{
		bool bHasSnapshotSystem = false;
		bool bNeedsProfileA = false;
		bool bNeedsProfileB = false;
		bool bNeedsProfileC = false;
	};

	void ValidateVATMaterial(const UFluxPrimeAnimationData* AnimationData, FFluxPrimeValidationReport& Report)
	{
		if (!AnimationData || !FMath::IsFinite(AnimationData->SampleRate) || AnimationData->SampleRate <= 0.0f)
		{
			return;
		}

#if WITH_EDITORONLY_DATA
		for (int32 MatIndex = 0; MatIndex < AnimationData->TargetMaterialInstances.Num(); ++MatIndex)
		{
			const TSoftObjectPtr<UMaterialInstanceConstant>& SoftMat = AnimationData->TargetMaterialInstances[MatIndex];
			UMaterialInstanceConstant* Material = SoftMat.Get();
			if (!Material) continue;

			float MatSampleRate = 0.0f;
			if (Material->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("SampleRate")), MatSampleRate, /*bOveriddenOnly=*/true)
				&& !FMath::IsNearlyEqual(MatSampleRate, AnimationData->SampleRate))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("VAT.MaterialSampleRateMismatch"),
					FString::Printf(TEXT("VAT %s TargetMaterialInstances[%d] (%s) SampleRate %g differs from asset SampleRate %g."),
						*AnimationData->GetName(), MatIndex, *Material->GetName(), MatSampleRate, AnimationData->SampleRate),
					EFluxPrimeValidationRole::Any, AnimationData,
					FString::Printf(TEXT("TargetMaterialInstances[%d]"), MatIndex),
					TEXT("Re-bake VAT or match the material SampleRate parameter to the animation asset."));
			}
		}
#endif
	}

	void ValidateVATSystems(const FFluxPrimeResolvedProfile& Context, const UFluxPrimeEntityCatalogConfiguration* Catalog,
		FFluxPrimeValidationReport& Report)
	{
		const TArray<FInstancedStruct>* Systems = GetSystemFragments(Context);
		if (!Systems || !Catalog) return;

		const FFloatProperty* SourceRateProp = FindFProperty<FFloatProperty>(
			FFluxPrimeAnimationSystem::StaticStruct(), TEXT("SourceFrameRate"));
		if (!SourceRateProp) return;

		TSet<const UFluxPrimeAnimationData*> SeenAnimations;
		TArray<const UFluxPrimeAnimationData*> CatalogAnimations;
		for (const FFluxPrimeArchetypeEntityCatalog& Entry : Catalog->ArchetypeEntityCatalog)
		{
			const UFluxPrimeAnimationData* Anim = ResolveAnimationData(Entry.EntityIdentity);
			if (Anim && !SeenAnimations.Contains(Anim))
			{
				SeenAnimations.Add(Anim);
				CatalogAnimations.Add(Anim);
			}
		}
		if (CatalogAnimations.IsEmpty()) return;

		for (int32 SysIndex = 0; SysIndex < Systems->Num(); ++SysIndex)
		{
			const FFluxPrimeAnimationSystem* AnimSys = (*Systems)[SysIndex].GetPtr<FFluxPrimeAnimationSystem>();
			if (!AnimSys) continue;

			const float SourceRate = SourceRateProp->GetPropertyValue_InContainer(AnimSys);
			const FString RateField = FString::Printf(TEXT("SystemFragments[%d].SourceFrameRate"), SysIndex);
			if (!FMath::IsFinite(SourceRate) || SourceRate <= 0.0f)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.SystemSampleRateMismatch"),
					FString::Printf(TEXT("Animation system SourceFrameRate %g must be finite and positive."), SourceRate),
					EFluxPrimeValidationRole::Any, Context.SystemsConfiguration, RateField,
					TEXT("Set SourceFrameRate to match the baked VAT SampleRate."));
				continue;
			}

			for (const UFluxPrimeAnimationData* Anim : CatalogAnimations)
			{
				if (FMath::IsFinite(Anim->SampleRate) && Anim->SampleRate > 0.0f
					&& !FMath::IsNearlyEqual(SourceRate, Anim->SampleRate))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.SystemSampleRateMismatch"),
						FString::Printf(TEXT("Animation system SourceFrameRate %g differs from VAT %s SampleRate %g."),
							SourceRate, *Anim->GetName(), Anim->SampleRate),
						EFluxPrimeValidationRole::Any, Context.SystemsConfiguration, RateField,
						TEXT("Align SourceFrameRate with the baked VAT SampleRate."));
				}
			}
		}
	}

	void ValidateVariants(const UFluxPrimeAnimationData* AnimationData,
		const FFluxPrimeAnimationDefinition& Definition, const FString& DefField,
		const FFluxPrimeGlobalRegistry& Registry, const FFluxPrimeValidationNotifyRoles& Roles,
		FFluxPrimePlaybackProfileRequirements& InOutReq, FFluxPrimeValidationReport& Report)
	{
		const TConstArrayView<FFluxPrimeAnimationVariant> Variants = UFluxPrimeAnimationData::GetEffectiveVariants(Definition);
		if (Variants.IsEmpty())
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.VariantsEmpty"),
				FString::Printf(TEXT("VAT %s state '%s' has no authored variants."),
					*AnimationData->GetName(), *Definition.StateTag.ToString()),
				EFluxPrimeValidationRole::Any, AnimationData,
				FString::Printf(TEXT("%s.Variants"), *DefField),
				TEXT("Add at least one clip variant to this state definition."));
			return;
		}

		if (Variants.Num() > 1)
		{
			InOutReq.bNeedsProfileA = true;
			if (Definition.bRerollOnLoop)
			{
				InOutReq.bNeedsProfileB = true;
			}
		}

		const bool bStrictPolicy = Variants.Num() > 1 || Definition.bRerollOnLoop || InOutReq.bHasSnapshotSystem;
		const EFluxPrimeAnimationAuthorityPolicy Policy =
			Roles.ClassifyDefinition(AnimationData, Definition, DefField, Variants, bStrictPolicy, Report);

		if (Definition.bRerollOnLoop && Policy != EFluxPrimeAnimationAuthorityPolicy::Cosmetic)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.RerollRequiresCosmetic"),
				FString::Printf(TEXT("VAT %s state '%s' enables bRerollOnLoop, which requires proven Cosmetic playback."),
					*AnimationData->GetName(), *Definition.StateTag.ToString()),
				EFluxPrimeValidationRole::Any, AnimationData,
				FString::Printf(TEXT("%s.bRerollOnLoop"), *DefField),
				TEXT("Disable bRerollOnLoop on gameplay states or remove gameplay notifies from this state."));
		}

		if (Policy == EFluxPrimeAnimationAuthorityPolicy::Gameplay)
		{
			if (!Definition.AnimationForceNotify)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("VAT.GameplayForceNotify"),
					FString::Printf(TEXT("VAT %s gameplay state '%s' has AnimationForceNotify disabled."),
						*AnimationData->GetName(), *Definition.StateTag.ToString()),
					EFluxPrimeValidationRole::Any, AnimationData,
					FString::Printf(TEXT("%s.AnimationForceNotify"), *DefField),
					TEXT("Enable AnimationForceNotify on gameplay states so spatial culling cannot suppress authoritative events."));
			}

			if (InOutReq.bHasSnapshotSystem)
			{
				if (Variants.Num() > 1)
				{
					InOutReq.bNeedsProfileC = true;
				}
				if (Variants.Num() > MaxReplicatedVariants)
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.ReplicatedVariantCap"),
						FString::Printf(TEXT("VAT %s gameplay state '%s' authors %d variants, exceeding the replicated cap of %d."),
							*AnimationData->GetName(), *Definition.StateTag.ToString(), Variants.Num(), MaxReplicatedVariants),
						EFluxPrimeValidationRole::Any, AnimationData,
						FString::Printf(TEXT("%s.Variants"), *DefField),
						TEXT("Reduce the variant count to 256 or fewer for replicated gameplay states."));
				}
			}
		}

		for (int32 VariantIndex = 0; VariantIndex < Variants.Num(); ++VariantIndex)
		{
			const FFluxPrimeAnimationVariant& Variant = Variants[VariantIndex];
			const FString VariantField = FString::Printf(TEXT("%s.Variants[%d]"), *DefField, VariantIndex);

			if (!FMath::IsFinite(Variant.Weight) || Variant.Weight <= 0.0f)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.VariantWeightInvalid"),
					FString::Printf(TEXT("VAT %s state '%s' variant %d has invalid weight %g; require finite > 0."),
						*AnimationData->GetName(), *Definition.StateTag.ToString(), VariantIndex, Variant.Weight),
					EFluxPrimeValidationRole::Any, AnimationData,
					FString::Printf(TEXT("%s.Weight"), *VariantField),
					TEXT("Set Weight to a finite positive value."));
			}

			if (Variant.AnimationIndex < 0)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.AnimationIndexNegative"),
					FString::Printf(TEXT("VAT %s state '%s' variant %d has negative AnimationIndex %d."),
						*AnimationData->GetName(), *Definition.StateTag.ToString(), VariantIndex, Variant.AnimationIndex),
					EFluxPrimeValidationRole::Any, AnimationData,
					FString::Printf(TEXT("%s.AnimationIndex"), *VariantField),
					TEXT("Set AnimationIndex to a clip index in the AnimToTexture asset."));
			}
			else if (!AnimationData->Animations.IsEmpty() &&
				!AnimationData->Animations.IsValidIndex(Variant.AnimationIndex))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.AnimationIndexOutOfRange"),
					FString::Printf(TEXT("VAT %s state '%s' variant %d uses AnimationIndex %d but the asset has %d clips."),
						*AnimationData->GetName(), *Definition.StateTag.ToString(), VariantIndex,
						Variant.AnimationIndex, AnimationData->Animations.Num()),
					EFluxPrimeValidationRole::Any, AnimationData,
					FString::Printf(TEXT("%s.AnimationIndex"), *VariantField),
					TEXT("Select an existing clip index."));
			}

			const bool bNumFramesValid = AnimationData->NumFrames >= 1 && AnimationData->NumFrames <= MaxBakedNumFrames;
			const int32 MaxAllowedEnd = bNumFramesValid ? FMath::Min(MaxFrameIndex, AnimationData->NumFrames - 1) : MaxFrameIndex;
			if (Variant.AnimationStartFrame < 0 ||
				Variant.AnimationEndFrame < Variant.AnimationStartFrame ||
				Variant.AnimationEndFrame > MaxAllowedEnd)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.FrameRange"),
					FString::Printf(TEXT("VAT %s state '%s' variant %d has frames %d-%d; require 0 <= Start <= End <= %d."),
						*AnimationData->GetName(), *Definition.StateTag.ToString(), VariantIndex,
						Variant.AnimationStartFrame, Variant.AnimationEndFrame, MaxAllowedEnd),
					EFluxPrimeValidationRole::Any, AnimationData, VariantField,
					TEXT("Fix the frame range or refresh bounds from the baked VAT clips."));
			}
			else if (AnimationData->Animations.IsValidIndex(Variant.AnimationIndex))
			{
				const FAnimToTextureAnimInfo& Clip = AnimationData->Animations[Variant.AnimationIndex];
				if (Variant.AnimationStartFrame < Clip.StartFrame ||
					Variant.AnimationEndFrame > Clip.EndFrame)
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.FrameOutsideClip"),
						FString::Printf(TEXT("VAT %s state '%s' variant %d frames %d-%d fall outside clip %d (%d-%d)."),
							*AnimationData->GetName(), *Definition.StateTag.ToString(), VariantIndex,
							Variant.AnimationStartFrame, Variant.AnimationEndFrame,
							Variant.AnimationIndex, Clip.StartFrame, Clip.EndFrame),
						EFluxPrimeValidationRole::Any, AnimationData, VariantField,
						TEXT("Use a range inside the selected clip."));
				}
			}

			// Per-variant overlap check: cross-variant frame reuse is legal; intra-clip overlap is an error.
			TSet<int32> VariantNotifyFrames;
			for (int32 NotifyIndex = 0; NotifyIndex < Variant.Notifies.Num(); ++NotifyIndex)
			{
				const FFluxPrimeAnimationNotify& Notify = Variant.Notifies[NotifyIndex];
				if (!Notify.AnimationNotifyTag.IsValid()) continue;

				const FString NotifyField = FString::Printf(TEXT("%s.Notifies[%d]"), *VariantField, NotifyIndex);

				if (!Registry.HasNotify(Notify.AnimationNotifyTag))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.NotifyTagUnregistered"),
						FString::Printf(TEXT("VAT %s state '%s' variant %d notify '%s' is not registered by any animation entry."),
							*AnimationData->GetName(), *Definition.StateTag.ToString(), VariantIndex,
							*Notify.AnimationNotifyTag.ToString()),
						EFluxPrimeValidationRole::Any, AnimationData, NotifyField,
						TEXT("Register the notify tag on some VAT entry or remove it."));
				}

				if (Notify.AnimationNotifyFrame < Variant.AnimationStartFrame ||
					Notify.AnimationNotifyFrame > Variant.AnimationEndFrame)
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.NotifyOutsideClip"),
						FString::Printf(TEXT("VAT %s state '%s' variant %d notify '%s' frame %d is outside %d-%d."),
							*AnimationData->GetName(), *Definition.StateTag.ToString(), VariantIndex,
							*Notify.AnimationNotifyTag.ToString(), Notify.AnimationNotifyFrame,
							Variant.AnimationStartFrame, Variant.AnimationEndFrame),
						EFluxPrimeValidationRole::Any, AnimationData, NotifyField,
						TEXT("Move the notify inside the variant's frame range."));
				}

				if (VariantNotifyFrames.Contains(Notify.AnimationNotifyFrame))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.NotifyOverlap"),
						FString::Printf(TEXT("VAT %s state '%s' variant %d has several notifies on frame %d; the runtime stores one pending notify per row."),
							*AnimationData->GetName(), *Definition.StateTag.ToString(), VariantIndex, Notify.AnimationNotifyFrame),
						EFluxPrimeValidationRole::Any, AnimationData, NotifyField,
						TEXT("Space the notify frames within the variant so each event can dispatch."));
				}
				else
				{
					VariantNotifyFrames.Add(Notify.AnimationNotifyFrame);
				}

				if (Notify.AnimationNotifyFrame == Variant.AnimationStartFrame && Roles.IsGameplay(Notify.AnimationNotifyTag))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("VAT.FirstSample"),
						FString::Printf(TEXT("VAT %s state '%s' variant %d places gameplay notify '%s' on start frame %d; initial entry suppresses frame-0 events."),
							*AnimationData->GetName(), *Definition.StateTag.ToString(), VariantIndex,
							*Notify.AnimationNotifyTag.ToString(), Notify.AnimationNotifyFrame),
						EFluxPrimeValidationRole::Any, AnimationData, NotifyField,
						TEXT("Move the gameplay notify past the clip start frame if it must fire on the first playback."));
				}
			}

			if (Variant.Notifies.Num() > 16)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("VAT.NotifyDense"),
					FString::Printf(TEXT("VAT %s state '%s' variant %d authors %d notifies; the runtime holds one pending notify per entity."),
						*AnimationData->GetName(), *Definition.StateTag.ToString(), VariantIndex, Variant.Notifies.Num()),
					EFluxPrimeValidationRole::Any, AnimationData,
					FString::Printf(TEXT("%s.Notifies"), *VariantField),
					TEXT("Keep variants sparse and space notify frames so each event can dispatch."));
			}
		}
	}

	void ValidateVAT(const FFluxPrimeResolvedProfile& Context, const UFluxPrimeEntityCatalogConfiguration* Catalog,
		const FFluxPrimeGlobalRegistry& Registry, FFluxPrimePlaybackProfileRequirements& OutRequirements,
		FFluxPrimeValidationReport& Report)
	{
		OutRequirements = {};
		const TArray<FInstancedStruct>* Systems = GetSystemFragments(Context);
		if (Systems)
		{
			for (const FInstancedStruct& Fragment : *Systems)
			{
				const FFluxPrimeBaseSystem* Base = Fragment.GetPtr<FFluxPrimeBaseSystem>();
				if (Base && Base->GetOrderClass() == EFluxPrimeOrderClass::Snapshot)
				{
					OutRequirements.bHasSnapshotSystem = true;
					break;
				}
			}
		}

		FFluxPrimeValidationNotifyRoles NotifyRoles;
		NotifyRoles.Collect(Systems);

		if (!Catalog) return;

		for (int32 Index = 0; Index < Catalog->ArchetypeEntityCatalog.Num(); ++Index)
		{
			const UFluxPrimeBaseEntityConfiguration* Identity =
				Catalog->ArchetypeEntityCatalog[Index].EntityIdentity;
			if (!Identity) continue;

			const UFluxPrimeAnimationData* AnimationData = ResolveAnimationData(Identity);
			if (!AnimationData) continue;

			if (!AnimationData->DataAnimations.IsEmpty() || !AnimationData->Animations.IsEmpty())
			{
				if (AnimationData->NumFrames < 1 || AnimationData->NumFrames > MaxBakedNumFrames)
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.NumFramesOutOfRange"),
						FString::Printf(TEXT("VAT %s NumFrames %d is outside the supported 1..%d frame budget."),
							*AnimationData->GetName(), AnimationData->NumFrames, MaxBakedNumFrames),
						EFluxPrimeValidationRole::Any, AnimationData, TEXT("NumFrames"),
						TEXT("Re-bake the VAT texture within 1..65,535 total frames."));
				}
				if (!FMath::IsFinite(AnimationData->SampleRate) || AnimationData->SampleRate <= 0.0f)
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.SampleRateInvalid"),
						FString::Printf(TEXT("VAT %s SampleRate %g must be finite and positive."),
							*AnimationData->GetName(), AnimationData->SampleRate),
						EFluxPrimeValidationRole::Any, AnimationData, TEXT("SampleRate"),
						TEXT("Set SampleRate to a positive frame rate matching the baked VAT data."));
				}
			}

			ValidateVATMaterial(AnimationData, Report);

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

				ValidateVariants(AnimationData, Definition, Field, Registry, NotifyRoles, OutRequirements, Report);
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

		ValidateVATSystems(Context, Catalog, Report);
	}

	const TArray<FFluxPrimeAnimationRowConfig>* FindPlaybackRowsArray(const UScriptStruct* Struct, const void* Data,
		const int32 Depth = 0)
	{
		if (!Struct || !Data || Depth > 3) return nullptr;

		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(*It))
			{
				const FStructProperty* Inner = CastField<FStructProperty>(ArrayProp->Inner);
				if (Inner && Inner->Struct == FFluxPrimeAnimationRowConfig::StaticStruct())
				{
					return ArrayProp->ContainerPtrToValuePtr<TArray<FFluxPrimeAnimationRowConfig>>(Data);
				}
			}
			else if (const FStructProperty* StructProp = CastField<FStructProperty>(*It))
			{
				if (StructProp->Struct != FFluxPrimeDataConfig::StaticStruct()
					&& StructProp->Struct != FInstancedStruct::StaticStruct())
				{
					if (const TArray<FFluxPrimeAnimationRowConfig>* Nested = FindPlaybackRowsArray(
						StructProp->Struct, StructProp->ContainerPtrToValuePtr<void>(Data), Depth + 1))
					{
						return Nested;
					}
				}
			}
		}
		return nullptr;
	}

	void ValidatePlaybackSchema(const FFluxPrimeResolvedProfile& Context,
		const FFluxPrimePlaybackProfileRequirements& Req, FFluxPrimeValidationReport& Report)
	{
		struct FPlaybackOwner
		{
			const UObject* Owner = nullptr;
			FString Path;
			const TArray<FFluxPrimeAnimationRowConfig>* Rows = nullptr;
			bool bClientActive = false;
			FGameplayTag CellIdTag;
			FGameplayTag RequestNotifyTag;
			bool bIsAnimationSystem = false;
		};

		TArray<FPlaybackOwner> Owners;

		if (Context.ManagerConfiguration)
		{
			for (const FInstancedStruct& Fragment : Context.ManagerConfiguration->ModuleFragments)
			{
				const FFluxPrimeBaseModule* Module = Fragment.GetPtr<FFluxPrimeBaseModule>();
				if (!Module) continue;
				const EFluxPrimeModuleRole Role = Module->GetModuleRole();
				if (Role != EFluxPrimeModuleRole::Data && Role != EFluxPrimeModuleRole::Spawner) continue;

				if (const TArray<FFluxPrimeAnimationRowConfig>* Rows =
					FindPlaybackRowsArray(Fragment.GetScriptStruct(), Fragment.GetMemory()))
				{
					FPlaybackOwner Entry;
					Entry.Owner = Context.ManagerConfiguration;
					Entry.Path = Role == EFluxPrimeModuleRole::Data
						? TEXT("ModuleFragments[Data].PlaybackRows")
						: TEXT("ModuleFragments[Spawner].PlaybackRows");
					Entry.Rows = Rows;
					Entry.bClientActive = (Role == EFluxPrimeModuleRole::Data);
					Owners.Add(MoveTemp(Entry));
				}
			}
		}

		if (const TArray<FInstancedStruct>* Systems = GetSystemFragments(Context))
		{
			for (int32 Index = 0; Index < Systems->Num(); ++Index)
			{
				const FFluxPrimeAnimationSystem* AnimSys = (*Systems)[Index].GetPtr<FFluxPrimeAnimationSystem>();
				if (!AnimSys) continue;

				const FStructProperty* ConfigProp = FindFProperty<FStructProperty>(
					FFluxPrimeAnimationSystem::StaticStruct(), TEXT("DataTagConfig"));
				if (!ConfigProp) continue;

				const FAnimationSystemDataTagConfig* TagCfg =
					ConfigProp->ContainerPtrToValuePtr<FAnimationSystemDataTagConfig>(AnimSys);
				if (!TagCfg) continue;

				FPlaybackOwner Entry;
				Entry.Owner = Context.SystemsConfiguration;
				Entry.Path = FString::Printf(TEXT("SystemFragments[%d].DataTagConfig.PlaybackRows"), Index);
				Entry.Rows = &TagCfg->PlaybackRows;
				Entry.bClientActive = AnimSys->AvailableOnLocalClient;
				Entry.CellIdTag = TagCfg->EntityDataCellIdConfig.EntityDataTag;
				Entry.RequestNotifyTag = TagCfg->EntityDataRequestAnimationNotifyConfig.EntityDataTag;
				Entry.bIsAnimationSystem = true;
				Owners.Add(MoveTemp(Entry));
			}
		}

		const UFluxPrimeDataStoreConfiguration* DataStore = Context.DataStoreIdentity;
		const FFluxPrimeAnimationRowConfig* ReferenceRow = nullptr;
		FString ReferencePath;
		bool bAnimationHasProfileA = false;
		bool bAnimationHasProfileB = false;
		bool bAnimationHasProfileC = false;
		bool bHasAnyAnimationOwner = false;

		for (const FPlaybackOwner& Owner : Owners)
		{
			if (!Owner.Rows) continue;
			if (Owner.bIsAnimationSystem)
			{
				bHasAnyAnimationOwner = true;
			}

			if (Owner.Rows->Num() > 1)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Playback.TooManyRows"),
					FString::Printf(TEXT("%s has %d entries; expected 0 (legacy) or 1 (Profiles A/B/C)."),
						*Owner.Path, Owner.Rows->Num()),
					EFluxPrimeValidationRole::Any, Owner.Owner, Owner.Path,
					TEXT("Keep at most one PlaybackRows configuration entry."));
				continue;
			}

			if (Owner.Rows->IsEmpty())
			{
				continue;
			}

			const FFluxPrimeAnimationRowConfig& Row = (*Owner.Rows)[0];
			const FString RowPath = FString::Printf(TEXT("%s[0]"), *Owner.Path);

			const bool bHasClip = Row.ActiveClipIndex.EntityDataTag.IsValid();
			const bool bHasCycle = Row.Cycle.EntityDataTag.IsValid();
			const bool bHasSerial = Row.RestartSerial.EntityDataTag.IsValid();
			const bool bHasPending = Row.PendingSample.EntityDataTag.IsValid();

			if (!bHasClip && !bHasCycle && !bHasSerial && !bHasPending)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Playback.EmptyRow"),
					FString::Printf(TEXT("%s is present but binds no playback tags."), *RowPath),
					EFluxPrimeValidationRole::Any, Owner.Owner, RowPath,
					TEXT("Remove the empty PlaybackRows entry or bind Profile A, B, or C tags."));
				continue;
			}

			if (!bHasClip || (bHasSerial != bHasPending) || (bHasSerial && !bHasCycle))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Playback.PartialProfile"),
					FString::Printf(TEXT("%s has an unrecognized partial playback profile (expected Profile A: ActiveClipIndex; Profile B: +Cycle; Profile C: +RestartSerial +PendingSample)."),
						*RowPath),
					EFluxPrimeValidationRole::Any, Owner.Owner, RowPath,
					TEXT("Complete Profile A, Profile B, or Profile C bindings."));
				continue;
			}

			const bool bIsProfileC = bHasClip && bHasCycle && bHasSerial && bHasPending;
			if (Owner.bIsAnimationSystem)
			{
				bAnimationHasProfileA = bHasClip;
				bAnimationHasProfileB = bHasClip && bHasCycle;
				bAnimationHasProfileC = bIsProfileC;
			}

			TSet<FGameplayTag> BoundTags;
			auto CheckColumn = [&](const FFluxPrimeDataConfig& Cfg, const TCHAR* FieldName, UScriptStruct* RequiredType, bool bBound)
			{
				if (!bBound) return;
				const FString ColPath = FString::Printf(TEXT("%s.%s"), *RowPath, FieldName);
				if (BoundTags.Contains(Cfg.EntityDataTag))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Playback.DuplicateTag"),
						FString::Printf(TEXT("%s reuses playback tag '%s'."), *ColPath, *Cfg.EntityDataTag.ToString()),
						EFluxPrimeValidationRole::Any, Owner.Owner, ColPath,
						TEXT("Assign a distinct tag to each playback column."));
				}
				else
				{
					BoundTags.Add(Cfg.EntityDataTag);
				}

				if (DataStore)
				{
					const FFluxPrimeDataConfigEditor* SchemaEntry = FindSchemaEntry(DataStore, Cfg.EntityDataTag);
					if (!SchemaEntry)
					{
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Playback.SchemaTagMissing"),
							FString::Printf(TEXT("%s binds tag '%s', which is missing from the datastore schema."),
								*ColPath, *Cfg.EntityDataTag.ToString()),
							EFluxPrimeValidationRole::Any, Owner.Owner, ColPath,
							TEXT("Add the playback tag to UFluxPrimeDataStoreConfiguration."));
					}
					else
					{
						if (SchemaEntry->StructType != RequiredType)
						{
							Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Playback.SchemaTypeMismatch"),
								FString::Printf(TEXT("%s expects %s, but schema tag '%s' declares %s."),
									*ColPath, *RequiredType->GetName(), *Cfg.EntityDataTag.ToString(),
									SchemaEntry->StructType ? *SchemaEntry->StructType->GetName() : TEXT("null")),
								EFluxPrimeValidationRole::Any, Owner.Owner, ColPath,
								TEXT("Match the schema entry's StructType to the required playback wrapper type."));
						}
						if ((bIsProfileC || Owner.bClientActive) && !SchemaEntry->AvailableOnLocalClient)
						{
							Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Playback.ClientBufferMissing"),
								FString::Printf(TEXT("%s requires AvailableOnLocalClient on schema tag '%s'."),
									*ColPath, *Cfg.EntityDataTag.ToString()),
								EFluxPrimeValidationRole::Client, Owner.Owner, ColPath,
								TEXT("Enable AvailableOnLocalClient on the playback schema entry."));
						}
					}
				}
			};

			CheckColumn(Row.ActiveClipIndex, TEXT("ActiveClipIndex"), FFluxPrimeWrapperInt32::StaticStruct(), bHasClip);
			CheckColumn(Row.Cycle, TEXT("Cycle"), FFluxPrimeWrapperUint32::StaticStruct(), bHasCycle);
			CheckColumn(Row.RestartSerial, TEXT("RestartSerial"), FFluxPrimeWrapperUint32::StaticStruct(), bHasSerial);
			CheckColumn(Row.PendingSample, TEXT("PendingSample"), FFluxPrimePendingAnimationSample::StaticStruct(), bHasPending);

			if (Owner.bIsAnimationSystem && bHasClip
				&& (Row.ActiveClipIndex.EntityDataTag == Owner.CellIdTag
					|| Row.ActiveClipIndex.EntityDataTag == Owner.RequestNotifyTag))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Playback.TagAlias"),
					FString::Printf(TEXT("%s.ActiveClipIndex aliases CellID or RequestAnimationNotify ('%s')."),
						*RowPath, *Row.ActiveClipIndex.EntityDataTag.ToString()),
					EFluxPrimeValidationRole::Any, Owner.Owner,
					FString::Printf(TEXT("%s.ActiveClipIndex"), *RowPath),
					TEXT("Use a dedicated tag for ActiveClipIndex."));
			}

			if (!ReferenceRow)
			{
				ReferenceRow = &Row;
				ReferencePath = RowPath;
			}
			else if (Row.ActiveClipIndex.EntityDataTag != ReferenceRow->ActiveClipIndex.EntityDataTag
				|| Row.Cycle.EntityDataTag != ReferenceRow->Cycle.EntityDataTag
				|| Row.RestartSerial.EntityDataTag != ReferenceRow->RestartSerial.EntityDataTag
				|| Row.PendingSample.EntityDataTag != ReferenceRow->PendingSample.EntityDataTag)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Playback.ParityMismatch"),
					FString::Printf(TEXT("%s bindings do not match %s."), *RowPath, *ReferencePath),
					EFluxPrimeValidationRole::Any, Owner.Owner, RowPath,
					TEXT("Bind identical PlaybackRows tags across Data, Spawner, and Animation."));
			}
		}

		// Asset-level profile tier requirements.
		if (bHasAnyAnimationOwner)
		{
			if (Req.bNeedsProfileC && !bAnimationHasProfileC)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Playback.ProfileCRequired"),
					TEXT("Multi-variant gameplay animation with snapshot replication requires Profile C (ActiveClipIndex, Cycle, RestartSerial, PendingSample)."),
					EFluxPrimeValidationRole::Any, Context.SystemsConfiguration, TEXT("SystemFragments"),
					TEXT("Bind all four Profile C playback tags on Data, Spawner, and Animation."));
			}
			else if (Req.bNeedsProfileB && !bAnimationHasProfileB)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Playback.ProfileBRequired"),
					TEXT("Multi-variant bRerollOnLoop animation requires Profile B or C (ActiveClipIndex + Cycle)."),
					EFluxPrimeValidationRole::Any, Context.SystemsConfiguration, TEXT("SystemFragments"),
					TEXT("Bind ActiveClipIndex and Cycle in PlaybackRows[0]."));
			}
			else if (Req.bNeedsProfileA && !bAnimationHasProfileA)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Playback.ProfileARequired"),
					TEXT("Multi-variant animation requires at least Profile A (ActiveClipIndex) in PlaybackRows[0]."),
					EFluxPrimeValidationRole::Any, Context.SystemsConfiguration, TEXT("SystemFragments"),
					TEXT("Bind ActiveClipIndex in PlaybackRows[0] on Data, Spawner, and Animation."));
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

	void ValidateDataConfigAgainstSchema(const FFluxPrimeDataConfig& Config, const FString& Path, const UObject* Owner,
		const bool bServer, const bool bClient, const UFluxPrimeDataStoreConfiguration* DataStore,
		const EFluxPrimeValidationRole Role, FFluxPrimeValidationReport& Report)
	{
		if (Role == EFluxPrimeValidationRole::Server && !bServer) return;
		if (Role == EFluxPrimeValidationRole::Client && !bClient) return;

		if (!Config.EntityDataTag.IsValid())
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.ConsumerTagEmpty"),
				FString::Printf(TEXT("%s requires a tag but none is set."), *Path),
				Role, Owner, Path,
				TEXT("Bind the consumer to a schema tag."));
			return;
		}

		if (!Config.ExpectedStructType)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.ConsumerTypeMissing"),
				FString::Printf(TEXT("%s reads tag '%s' but declares no expected struct type."),
					*Path, *Config.EntityDataTag.ToString()),
				Role, Owner, Path,
				TEXT("Bind the expected struct type."));
			return;
		}

		const FFluxPrimeDataConfigEditor* SchemaEntry = FindSchemaEntry(DataStore, Config.EntityDataTag);
		if (!SchemaEntry)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.ConsumerTagMissing"),
				FString::Printf(TEXT("%s reads tag '%s', which the datastore schema does not declare."),
					*Path, *Config.EntityDataTag.ToString()),
				Role, Owner, Path,
				TEXT("Add the tag to the datastore identity."));
			return;
		}

		if (SchemaEntry->StructType != Config.ExpectedStructType)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.ConsumerTypeMismatch"),
				FString::Printf(TEXT("%s reads tag '%s' as %s, but the schema declares %s."),
					*Path, *Config.EntityDataTag.ToString(),
					*Config.ExpectedStructType->GetName(),
					SchemaEntry->StructType ? *SchemaEntry->StructType->GetName() : TEXT("null")),
				Role, Owner, Path,
				TEXT("Bind the type the schema declares, or change the schema entry."));
		}

		// Generic FRotator vs FVector misbinding guard driven solely by rotation-field semantics and struct type.
		{
			int32 LastDot = INDEX_NONE;
			const FString LeafName = Path.FindLastChar(TEXT('.'), LastDot) ? Path.Mid(LastDot + 1) : Path;
			const bool bIsRotationField = LeafName.Contains(TEXT("Rotation"), ESearchCase::IgnoreCase)
				&& !LeafName.Contains(TEXT("Rate"), ESearchCase::IgnoreCase)
				&& !LeafName.Contains(TEXT("Speed"), ESearchCase::IgnoreCase)
				&& !LeafName.Contains(TEXT("Axis"), ESearchCase::IgnoreCase)
				&& !LeafName.Contains(TEXT("Yaw"), ESearchCase::IgnoreCase);
			if (bIsRotationField
				&& (Config.ExpectedStructType == TBaseStructure<FVector>::Get()
					|| SchemaEntry->StructType == TBaseStructure<FVector>::Get()))
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.RotationTypeMismatch"),
					FString::Printf(TEXT("%s is a rotation binding but uses FVector (tag '%s'); bind an FRotator schema column instead."),
						*Path, *Config.EntityDataTag.ToString()),
					Role, Owner, Path,
					TEXT("Bind this rotation field to an FRotator datastore tag rather than an FVector position tag."));
			}
		}

		if (Role == EFluxPrimeValidationRole::Client && !SchemaEntry->AvailableOnLocalClient)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Datastore.ClientBufferMissing"),
				FString::Printf(TEXT("%s runs on the client and reads tag '%s', which is not allocated on clients."),
					*Path, *Config.EntityDataTag.ToString()),
				Role, Owner, Path,
				TEXT("Enable AvailableOnLocalClient on the schema entry, or stop the consumer from running on clients."));
		}
	}

	void ValidateDatastoreConsumers(const FFluxPrimeResolvedProfile& Context, const EFluxPrimeValidationRole Role,
		FFluxPrimeValidationReport& Report)
	{
		const UFluxPrimeDataStoreConfiguration* DataStore = Context.DataStoreIdentity;
		if (!DataStore || !Context.ManagerConfiguration) return;

		TArray<FFluxPrimeConsumerConfig> Consumers;
		CollectManagerConsumers(Context.ManagerConfiguration, Consumers);

		TArray<FFluxPrimeDataConsumer> DeclaredConsumers;
		auto ValidateDeclared = [&](const FString& BasePath, const UObject* Owner)
		{
			for (const FFluxPrimeDataConsumer& Declared : DeclaredConsumers)
			{
				const FString Path = Declared.Field.IsEmpty()
					? BasePath
					: FString::Printf(TEXT("%s.%s"), *BasePath, *Declared.Field);
				ValidateDataConfigAgainstSchema(Declared.Config, Path, Owner,
					Declared.bServer, Declared.bClient, DataStore, Role, Report);
			}
			DeclaredConsumers.Reset();
		};

		if (Context.EntityCatalog)
		{
			TSet<const UFluxPrimeStateConfiguration*> SeenStateConfigs;
			for (const FFluxPrimeArchetypeEntityCatalog& Entry : Context.EntityCatalog->ArchetypeEntityCatalog)
			{
				const UFluxPrimeStateConfiguration* StateConfig = Entry.EntityIdentity ? Entry.EntityIdentity->StateIdentity : nullptr;
				if (!StateConfig || SeenStateConfigs.Contains(StateConfig)) continue;
				SeenStateConfigs.Add(StateConfig);

				for (int32 Index = 0; Index < StateConfig->StateData.Num(); ++Index)
				{
					const FFluxPrimeStateDataEditor& StateData = StateConfig->StateData[Index];
					const FInstancedStruct& Fragment = StateData.State;
					const FString Path = FString::Printf(TEXT("StateData[%d].State"), Index);
					CollectDataConfigsFromStruct(Fragment.GetScriptStruct(), Fragment.GetMemory(),
						Path, true, true, StateConfig, Consumers, 0);
					if (const FFluxPrimeBaseState* State = Fragment.GetPtr<FFluxPrimeBaseState>())
					{
						State->GetDataConsumers(DeclaredConsumers);
						ValidateDeclared(Path, StateConfig);
					}

					const FFluxPrimeBaseStateTransition* Transition =
						StateData.Transition.GetPtr<FFluxPrimeBaseStateTransition>();
					if (!Transition) continue;

					const FString TransitionPath = FString::Printf(TEXT("StateData[%d].Transition"), Index);
					CollectDataConfigsFromStruct(StateData.Transition.GetScriptStruct(), StateData.Transition.GetMemory(),
						TransitionPath, true, true, StateConfig, Consumers, 0);

					const TArray<FFluxPrimeTransitionFragment>& Fragments = Transition->GetTransitionFragments();
					for (int32 FragmentIndex = 0; FragmentIndex < Fragments.Num(); ++FragmentIndex)
					{
						const FFluxPrimeBaseTransition* BaseTransition =
							Fragments[FragmentIndex].TransitionFragment.GetPtr<FFluxPrimeBaseTransition>();
						if (!BaseTransition) continue;

						BaseTransition->GetDataConsumers(DeclaredConsumers);
						ValidateDeclared(FString::Printf(TEXT("%s[%d]"), *TransitionPath, FragmentIndex), StateConfig);
					}
				}
			}
		}

		for (const FFluxPrimeConsumerConfig& Consumer : Consumers)
		{
			ValidateDataConfigAgainstSchema(Consumer.Config, Consumer.Path, Consumer.Owner,
				Consumer.bServer, Consumer.bClient, DataStore, Role, Report);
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

			const FFluxPrimeBaseSystem* BaseSystem = Fragment.GetPtr<FFluxPrimeBaseSystem>();
			if (!BaseSystem) continue;

			FFluxPrimeSystemFacts Facts;
			BaseSystem->GetConfigurationFacts(Facts);

			if (!Facts.ProducedNotifyTags.IsEmpty())
			{
				bHasProducer = true;
			}

			for (const FFluxPrimeTagFact& Consumed : Facts.ConsumedNotifyTags)
			{
				bHasHandler = true;
				const FString Field = Consumed.Field.IsEmpty() ? TEXT("SystemFragments") : Consumed.Field;

				if (!Consumed.Tag.IsValid())
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Notify.EmptyTag"),
						FString::Printf(TEXT("%s has an empty NotifyTag and can match INDEX_NONE."),
							*Consumed.Owner),
						Role, Context.SystemsConfiguration, Field,
						TEXT("Assign the VAT notify tag this handler consumes."));
					continue;
				}

				if (!Registry.HasNotify(Consumed.Tag))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Notify.UnregisteredTag"),
						FString::Printf(TEXT("%s consumes notify '%s', which no VAT entry produces."),
							*Consumed.Owner, *Consumed.Tag.ToString()),
						Role, Context.SystemsConfiguration, Field,
						TEXT("Author the notify tag on a VAT entry or remove the handler."));
				}

				HandlerCounts.FindOrAdd(Consumed.Tag) += 1;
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

			const FFluxPrimeBaseSystem* BaseSystem = Fragment.GetPtr<FFluxPrimeBaseSystem>();
			if (!BaseSystem) continue;

			FFluxPrimeSystemFacts Facts;
			BaseSystem->GetConfigurationFacts(Facts);

			if (Facts.ProvidedCapabilities.ContainsByPredicate([](const FFluxPrimeCapabilityFact& Cap)
			{
				return Cap.Capability == AbilityExecutorCapability;
			}))
			{
				bHasAbilitySystem = true;
			}

			if (Facts.RequiredCapabilities.ContainsByPredicate([](const FFluxPrimeCapabilityFact& Cap)
			{
				return Cap.Capability == AbilityExecutorCapability;
			}))
			{
				bHasNotifyAbilityHandler = true;
			}

			for (const FFluxPrimeTagFact& AbilityFact : Facts.AbilityTags)
			{
				if (!AbilityFact.Tag.IsValid())
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Ability.EmptyFragmentIdentity"),
						FString::Printf(TEXT("%s has an empty Identity tag."), *AbilityFact.Owner),
						Role, Context.SystemsConfiguration,
						AbilityFact.Field.IsEmpty() ? TEXT("SystemFragments") : AbilityFact.Field,
						TEXT("Assign the ability identity this executor handles."));
					continue;
				}

				FragmentCounts.FindOrAdd(AbilityFact.Tag) += 1;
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
			const UFluxPrimeBaseEntityConfiguration* Identity =
				Context.EntityCatalog->ArchetypeEntityCatalog[Index].EntityIdentity;
			if (!Identity) continue;

			FFluxPrimeEntityFacts EntityFacts;
			Identity->GetConfigurationFacts(EntityFacts);

			for (const FFluxPrimeTagFact& Requested : EntityFacts.RequestedAbilityTags)
			{
				if (!Requested.Tag.IsValid()) continue;
				const FString Field = Requested.Field.IsEmpty() ? TEXT("AbilityIdentity") : Requested.Field;

				if (!bHasAbilitySystem)
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Ability.NoExecutor"),
						FString::Printf(TEXT("Identity '%s' requests ability '%s' but no ability system runs on this role."),
							*Identity->Identity.ToString(), *Requested.Tag.ToString()),
						Role, Identity, Field,
						TEXT("Enable an ability system on this role."));
					continue;
				}

				if (!FragmentCounts.Find(Requested.Tag))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Ability.UnmatchedIdentity"),
						FString::Printf(TEXT("Identity '%s' requests ability '%s' but no ability fragment handles it."),
							*Identity->Identity.ToString(), *Requested.Tag.ToString()),
						Role, Identity, Field,
						TEXT("Add an ability fragment with this identity."));
				}
			}
		}

		if (bHasNotifyAbilityHandler && !bHasAbilitySystem)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Ability.NotifyWithoutSystem"),
				TEXT("A notify handler requests abilities on this role but no ability system processes the request."),
				Role, Context.SystemsConfiguration, TEXT("SystemFragments"),
				TEXT("Enable an ability system on this role."));
		}

		(void)Registry;
	}

	void ValidateSystemOrderRole(const FFluxPrimeResolvedProfile& Context, const EFluxPrimeValidationRole Role,
		FFluxPrimeValidationReport& Report)
	{
		const TArray<FInstancedStruct>* Systems = GetSystemFragments(Context);
		if (!Systems) return;

		struct FActiveSystemEntry
		{
			int32 Index = INDEX_NONE;
			EFluxPrimeOrderClass OrderClass = EFluxPrimeOrderClass::Neutral;
		};

		TArray<FActiveSystemEntry> ActiveSystems;
		TArray<int32> SnapshotIndices;
		TArray<int32> InterpolationIndices;
		TArray<int32> RenderIndices;

		for (int32 Index = 0; Index < Systems->Num(); ++Index)
		{
			const FInstancedStruct& Fragment = (*Systems)[Index];
			if (!IsSystemActiveForRole(Fragment, Role)) continue;

			const FFluxPrimeBaseSystem* Base = Fragment.GetPtr<FFluxPrimeBaseSystem>();
			if (!Base) continue;

			const EFluxPrimeOrderClass OrderClass = Base->GetOrderClass();
			ActiveSystems.Add({ Index, OrderClass });

			if (OrderClass == EFluxPrimeOrderClass::Snapshot)
			{
				SnapshotIndices.Add(Index);
			}
			else if (OrderClass == EFluxPrimeOrderClass::Interpolation)
			{
				InterpolationIndices.Add(Index);
			}
			else if (OrderClass == EFluxPrimeOrderClass::Render)
			{
				RenderIndices.Add(Index);
			}
		}

		if (Role == EFluxPrimeValidationRole::Server)
		{
			for (const int32 Snapshot : SnapshotIndices)
			{
				for (const FActiveSystemEntry& Entry : ActiveSystems)
				{
					if (!FluxPrimeCapabilities::MustRunBeforeSnapshot(Entry.OrderClass)) continue;
					if (Entry.Index < Snapshot) continue;

					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("SystemOrder.SimulationAfterSnapshot"),
						FString::Printf(TEXT("SystemFragments[%d] must run before snapshot at index %d; ")
							TEXT("snapshot captures authoritative simulation state."),
							Entry.Index, Snapshot),
						Role, Context.SystemsConfiguration,
						FString::Printf(TEXT("SystemFragments[%d]"), Entry.Index),
						TEXT("Move the simulation system before the snapshot system."));
				}
			}

			for (const int32 Render : RenderIndices)
			{
				for (const FActiveSystemEntry& Entry : ActiveSystems)
				{
					const bool bIsPreRender = FluxPrimeCapabilities::MustRunBeforeSnapshot(Entry.OrderClass)
						|| Entry.OrderClass == EFluxPrimeOrderClass::Snapshot;
					if (!bIsPreRender) continue;
					if (Render > Entry.Index) continue;

					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("SystemOrder.RenderBeforeSimulation"),
						FString::Printf(TEXT("Render system at index %d must run after simulation system at index %d."),
							Render, Entry.Index),
						Role, Context.SystemsConfiguration,
						FString::Printf(TEXT("SystemFragments[%d]"), Render),
						TEXT("Move the render system after simulation and snapshot systems."));
					break;
				}
			}
		}
		else if (Role == EFluxPrimeValidationRole::Client)
		{
			for (const int32 Interpolation : InterpolationIndices)
			{
				for (const FActiveSystemEntry& Entry : ActiveSystems)
				{
					if (Entry.OrderClass == EFluxPrimeOrderClass::Snapshot)
					{
						if (Entry.Index < Interpolation) continue;
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("SystemOrder.SnapshotAfterInterpolation"),
							FString::Printf(TEXT("Snapshot system at index %d must run before interpolation at index %d; ")
								TEXT("interpolation consumes the sample the snapshot publishes."),
								Entry.Index, Interpolation),
							Role, Context.SystemsConfiguration,
							FString::Printf(TEXT("SystemFragments[%d]"), Entry.Index),
							TEXT("Move the snapshot system before the interpolation system."));
					}
					else if (FluxPrimeCapabilities::MustRunBeforeInterpolation(Entry.OrderClass))
					{
						if (Entry.Index < Interpolation) continue;
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("SystemOrder.PrerequisiteAfterInterpolation"),
							FString::Printf(TEXT("SystemFragments[%d] must run before interpolation at index %d; ")
								TEXT("interpolation writes the simulation position buffer."),
								Entry.Index, Interpolation),
							Role, Context.SystemsConfiguration,
							FString::Printf(TEXT("SystemFragments[%d]"), Entry.Index),
							TEXT("Move the system before the interpolation system."));
					}
				}

				for (const int32 Render : RenderIndices)
				{
					if (Render > Interpolation) continue;
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("SystemOrder.RenderBeforeInterpolation"),
						FString::Printf(TEXT("Render system at index %d must run after interpolation at index %d."),
							Render, Interpolation),
						Role, Context.SystemsConfiguration,
						FString::Printf(TEXT("SystemFragments[%d]"), Render),
						TEXT("Move the render system after the interpolation system."));
				}
			}

			for (const int32 Render : RenderIndices)
			{
				for (const int32 Snapshot : SnapshotIndices)
				{
					if (Render > Snapshot) continue;
					if (FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Render) >
						FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Snapshot))
					{
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("SystemOrder.RenderBeforeSnapshot"),
							FString::Printf(TEXT("Render system at index %d must run after snapshot at index %d."),
								Render, Snapshot),
							Role, Context.SystemsConfiguration,
							FString::Printf(TEXT("SystemFragments[%d]"), Render),
							TEXT("Move the render system after the snapshot system."));
					}
				}
			}
		}
	}

	void ValidateSystems(const FFluxPrimeResolvedProfile& Context, const FFluxPrimeGlobalRegistry& Registry,
		FFluxPrimeValidationReport& Report)
	{
		const TArray<FInstancedStruct>* Systems = GetSystemFragments(Context);
		if (!Systems) return;

		const FFluxPrimeConfigurationView View = MakeConfigurationView(Context, Context.EntityCatalog, &Registry,
			ResolveManagerDomain(Context.ManagerConfiguration));

		for (int32 Index = 0; Index < Systems->Num(); ++Index)
		{
			const FFluxPrimeBaseSystem* Base = (*Systems)[Index].GetPtr<FFluxPrimeBaseSystem>();
			if (!Base) continue;

			TArray<FFluxPrimeConfigDiagnostic> SystemDiagnostics;
			Base->ValidateConfiguration(View, SystemDiagnostics);
			AppendCapabilityDiagnostics(SystemDiagnostics, Report, FString::Printf(TEXT("SystemFragments[%d]"), Index));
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
	ValidateDomains(Context, Context.EntityCatalog, Registry, Report);
	ValidateState(Context, Context.EntityCatalog, Registry, Report);
	FFluxPrimePlaybackProfileRequirements PlaybackRequirements;
	ValidateVAT(Context, Context.EntityCatalog, Registry, PlaybackRequirements, Report);
	ValidateDatastoreSchema(Context, Report);
	ValidatePlaybackSchema(Context, PlaybackRequirements, Report);
	ValidateSystems(Context, Registry, Report);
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

FFluxPrimeValidationReport FFluxPrimeValidationService::ValidateDraft(const UFluxPrimeBaseEntityConfiguration* Identity,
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

	FFluxPrimeConfigReference AnimRef;
	if (FindAnimationReference(Identity, AnimRef) && !AnimRef.Asset.IsValid())
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("Draft.VATMissing"),
			TEXT("The draft has no VAT asset; registration requires one."),
			EFluxPrimeValidationRole::Any, Identity, TEXT("AnimationData"),
			TEXT("Create or assign a VAT asset before registration."));
	}

	if (Identity->Size.Min > Identity->Size.Max
		|| Identity->Size.Min < 0
		|| Identity->Size.Max > MaxPoolOrSize)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Draft.SizeRange"),
			FString::Printf(TEXT("The draft size range [%d..%d] is inverted or outside 0..%d."),
				Identity->Size.Min, Identity->Size.Max, MaxPoolOrSize),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Size"),
			TEXT("Set Size Min <= Max between 1 and 32767."));
	}

	FFluxPrimeConfigurationView View;
	View.Domain = Identity->GetDomainName();
	TArray<FFluxPrimeConfigDiagnostic> DraftDiagnostics;
	Identity->ValidateConfiguration(View, EFluxPrimeValidationPass::Draft, DraftDiagnostics);
	AppendCapabilityDiagnostics(DraftDiagnostics, Report);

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

	const FName ManagerDomain = ResolveManagerDomain(Context.ManagerConfiguration);
	const FFluxPrimeDomainDescriptor* ManagerDescriptor = !ManagerDomain.IsNone()
		? FFluxPrimeStateMachineRegistry::Get().FindDomain(ManagerDomain)
		: nullptr;
	const int32 MaxCatalogEntries = ResolveMaxCatalogEntries(ManagerDescriptor);

	if (CatalogIndex < 0 || CatalogIndex >= MaxCatalogEntries)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.OrdinalRange"),
			FString::Printf(TEXT("Catalog ordinal %d is outside 0..%d."), CatalogIndex, FMath::Max(0, MaxCatalogEntries - 1)),
			EFluxPrimeValidationRole::Any, Context.EntityCatalog, TEXT("ArchetypeEntityCatalog"),
			FString::Printf(TEXT("Keep the catalog at or below %d entries."), MaxCatalogEntries));
	}

	if (Entry.TotalEntityOnPool < 1 || Entry.TotalEntityOnPool > MaxPoolOrSize)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.PoolRange"),
			FString::Printf(TEXT("Pool capacity %d is outside 1..%d."), Entry.TotalEntityOnPool, MaxPoolOrSize),
			EFluxPrimeValidationRole::Any, Context.EntityCatalog, EntryPath(CatalogIndex) + TEXT(".TotalEntityOnPool"),
			TEXT("Set a pool capacity between 1 and 32767."));
	}

	const UFluxPrimeBaseEntityConfiguration* Identity = Entry.EntityIdentity;
	UClass* RequiredIdentityClass = (ManagerDescriptor && !ManagerDescriptor->bAcceptsNeutralIdentity &&
		ManagerDescriptor->GetDefaultIdentityClass)
		? ManagerDescriptor->GetDefaultIdentityClass()
		: nullptr;

	if (!Identity || (RequiredIdentityClass && !Identity->IsA(RequiredIdentityClass)))
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.IdentityClass"),
			RequiredIdentityClass
				? FString::Printf(TEXT("The candidate entry requires %s."), *RequiredIdentityClass->GetName())
				: TEXT("The candidate entry has no entity identity."),
			EFluxPrimeValidationRole::Any, Context.EntityCatalog, EntryPath(CatalogIndex) + TEXT(".EntityIdentity"),
			TEXT("Select a compatible entity identity."));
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
			const UFluxPrimeBaseEntityConfiguration* Existing =
				Catalog->ArchetypeEntityCatalog[Index].EntityIdentity;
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

	UObject* ResolvedMesh = nullptr;
	if (Identity->Mesh.IsNull() || !DoesSoftReferenceResolve(Identity->Mesh.ToSoftObjectPath(), ResolvedMesh))
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.MeshUnresolved"),
			TEXT("The candidate identity has no resolvable mesh."),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Mesh"),
			TEXT("Assign a static mesh."));
	}

	FFluxPrimeConfigReference AnimRef;
	if (FindAnimationReference(Identity, AnimRef) && AnimRef.bRequiredForRegistration)
	{
		UObject* ResolvedAnimation = nullptr;
		if (!AnimRef.Asset.IsValid() || !DoesSoftReferenceResolve(AnimRef.Asset, ResolvedAnimation))
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.VATUnresolved"),
				TEXT("The candidate identity has no resolvable VAT asset."),
				EFluxPrimeValidationRole::Any, Identity, TEXT("AnimationData"),
				TEXT("Assign a VAT asset."));
		}
	}

	if (Identity->Size.Min > Identity->Size.Max
		|| Identity->Size.Min < 1
		|| Identity->Size.Max > MaxPoolOrSize)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.SizeRange"),
			FString::Printf(TEXT("Size range [%d..%d] is inverted or outside 1..%d."),
				Identity->Size.Min, Identity->Size.Max, MaxPoolOrSize),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Size"),
			TEXT("Set Size Min <= Max between 1 and 32767."));
	}

	FFluxPrimeCatalogCandidate Candidate;
	Candidate.Identity = Identity;
	Candidate.Ordinal = CatalogIndex;
	Candidate.PoolCapacity = Entry.TotalEntityOnPool;
	Candidate.SourceCatalog = FSoftObjectPath(Context.EntityCatalog);
	Candidate.IdentityOwner = FSoftObjectPath(Identity);
	Candidate.FieldPrefix = EntryPath(CatalogIndex);
	const FFluxPrimeConfigurationView View = MakeConfigurationView(Context, Context.EntityCatalog, &Registry,
		Identity->GetDomainName(), EFluxPrimeConfigRole::Any, &Candidate);
	TArray<FFluxPrimeConfigDiagnostic> EntityDiagnostics;
	Identity->ValidateConfiguration(View, EFluxPrimeValidationPass::CatalogEntry, EntityDiagnostics);
	AppendCapabilityDiagnostics(EntityDiagnostics, Report);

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
