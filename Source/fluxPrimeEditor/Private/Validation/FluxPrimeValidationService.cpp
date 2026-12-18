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
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "Framework/Data/FluxPrimeStateData.h"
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
#include "Misc/PackageName.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UnrealType.h"

namespace
{
	constexpr int32 MaxCatalogEntries = 128;
	constexpr int32 MaxPoolOrSize = 32767;
	constexpr int32 MaxFrameIndex = 65535;
	const FName AnimationSlotName(TEXT("Animation"));
	const FName AbilityExecutorCapability(TEXT("AbilityExecutor"));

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
			const FFluxPrimeBaseModule* BaseModule = Fragment.GetPtr<FFluxPrimeBaseModule>();
			if (!BaseModule) continue;

			if (BaseModule->GetModuleRole() == EFluxPrimeModuleRole::Data)
			{
				CollectDataConfigsFromStruct(Fragment.GetScriptStruct(), Fragment.GetMemory(),
					TEXT("ModuleFragments[Data]"), true, true, Manager, Out, 0);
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

				CollectDataConfigsFromStruct(Systems[Index].GetScriptStruct(), Systems[Index].GetMemory(),
					FString::Printf(TEXT("SystemFragments[%d]"), Index),
					Base->AvailableOnLocalServer, Base->AvailableOnLocalClient, SystemsConfig, Out, 0);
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

		if (Entries.Num() > MaxCatalogEntries)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.TooManyEntries"),
				FString::Printf(TEXT("The catalog has %d entries; ordinals travel as int8 and the limit is %d."),
					Entries.Num(), MaxCatalogEntries),
				EFluxPrimeValidationRole::Any, Catalog, TEXT("ArchetypeEntityCatalog"),
				TEXT("Split the catalog or remove entries so the ordinal stays within 0..127."));
		}

		TSet<FName> IdentityNames;

		const FName ManagerDomain = ResolveManagerDomain(Context.ManagerConfiguration);
		const FFluxPrimeDomainDescriptor* ManagerDescriptor = !ManagerDomain.IsNone()
			? FFluxPrimeStateMachineRegistry::Get().FindDomain(ManagerDomain)
			: nullptr;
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

			if (BaseIdentity->Size < 1 || BaseIdentity->Size > MaxPoolOrSize)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.SizeRange"),
					FString::Printf(TEXT("Identity '%s' has size %d; the int16 size buffer requires 1..%d."),
						*BaseIdentity->Identity.ToString(), BaseIdentity->Size, MaxPoolOrSize),
					EFluxPrimeValidationRole::Any, BaseIdentity, TEXT("Size"),
					TEXT("Set Size between 1 and 32767."));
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
				const FFluxPrimeRegisteredTransitionWrapperType* WrapperEntry = TransitionStruct
					? MachineRegistry.FindTransitionWrapper(TransitionStruct)
					: nullptr;
				if (TransitionStruct && (!WrapperEntry || WrapperEntry->DomainName != Domain))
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

						const FFluxPrimeRegisteredTransitionType* TransitionEntry =
							MachineRegistry.FindTransition(FragmentStruct);
						if (!TransitionEntry || TransitionEntry->DomainName != Domain)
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

}

#include "Materials/MaterialInterface.h"

namespace FluxPrimeVATValidation
{
	// Keep this pass independent of the domain that supplied the role facts.
	void ValidateVariants(const UFluxPrimeAnimationData& Asset, int32 DefinitionIndex,
		const FFluxPrimeGlobalRegistry& Registry, const FFluxPrimeSystemFacts& Handlers,
		FFluxPrimeValidationReport& Report)
	{
		const auto& Definition = Asset.DataAnimations[DefinitionIndex];
		const auto Variants = UFluxPrimeAnimationData::GetEffectiveVariants(Definition);
		const FString StateField = FString::Printf(TEXT("DataAnimations[%d]"), DefinitionIndex);
		const FString ListField = StateField + TEXT(".Variants");
		auto Issue = [&](FName Code, const FString& Path, const FString& Message,
			EFluxPrimeDiagnosticSeverity Severity = EFluxPrimeDiagnosticSeverity::Error)
		{
			Report.Add(Severity, Code, FString::Printf(TEXT("%s %s: %s"), *Asset.GetName(), *Path, *Message),
				EFluxPrimeValidationRole::Any, &Asset, Path);
		};

		if (Variants.IsEmpty())
		{
			Issue(TEXT("VAT.VariantsEmpty"), ListField, TEXT("Select at least one baked clip."));
			return;
		}

		bool bUnknown = false;
		TMap<FGameplayTag, int32> RequiredCounts;
		TArray<TArray<FGameplayTag>> Gameplay;
		int32 Reference = 0;
		for (int32 Index = 0; Index < Variants.Num(); ++Index)
		{
			const auto& Variant = Variants[Index];
			const FString Field = FString::Printf(TEXT("%s[%d]"), *ListField, Index);
			if (!FMath::IsFinite(Variant.Weight) || Variant.Weight <= 0.f)
			{
				Issue(TEXT("VAT.Weight"), Field + TEXT(".Weight"), TEXT("Use a finite positive weight."));
			}
			const bool bBaked = Asset.Animations.IsValidIndex(Variant.AnimationIndex);
			if (!bBaked)
			{
				Issue(Variant.AnimationIndex < 0 ? TEXT("VAT.AnimationIndexNegative") : TEXT("VAT.AnimationIndexOutOfRange"),
					Field + TEXT(".AnimationIndex"), FString::Printf(TEXT("No baked clip at index %d."), Variant.AnimationIndex));
			}
			const int32 Start = Variant.AnimationStartFrame;
			const int32 End = Variant.AnimationEndFrame;
			if (Start < 0 || End < Start || End >= Asset.NumFrames || End >= MaxFrameIndex)
			{
				Issue(TEXT("VAT.FrameRange"), Field + (Start < 0 ? TEXT(".AnimationStartFrame") : TEXT(".AnimationEndFrame")),
					FString::Printf(TEXT("Invalid inclusive bounds [%d, %d] for %d frames."), Start, End, Asset.NumFrames));
			}
			else if (bBaked)
			{
				const auto& Clip = Asset.Animations[Variant.AnimationIndex];
				if (Start != Clip.StartFrame || End != Clip.EndFrame)
				{
					Issue(TEXT("VAT.FrameOutsideClip"), Field + (Start != Clip.StartFrame
						? TEXT(".AnimationStartFrame") : TEXT(".AnimationEndFrame")),
						FString::Printf(TEXT("Refresh bounds to [%d, %d] and review absolute notify frames."), Clip.StartFrame, Clip.EndFrame));
				}
			}

			const FString EventsField = Field + TEXT(".Notifies");
			if (Variant.Notifies.Num() > 16)
			{
				Issue(TEXT("VAT.NotifyDense"), EventsField, TEXT("More than 16 notifies share a single pending event slot."),
					EFluxPrimeDiagnosticSeverity::Warning);
			}

			TSet<int32> Frames;
			TArray<int32> GameplayIndices;
			for (int32 Event = 0; Event < Variant.Notifies.Num(); ++Event)
			{
				const auto& Notify = Variant.Notifies[Event];
				const FString Path = FString::Printf(TEXT("%s[%d]"), *EventsField, Event);
				const int32 Frame = Notify.AnimationNotifyFrame;
				if (Frame < Start || Frame > End || (bBaked && (Frame < Asset.Animations[Variant.AnimationIndex].StartFrame
					|| Frame > Asset.Animations[Variant.AnimationIndex].EndFrame)))
				{
					Issue(TEXT("VAT.NotifyOutsideClip"), Path + TEXT(".AnimationNotifyFrame"),
						FString::Printf(TEXT("Move absolute frame %d inside the selected clip."), Frame));
				}
				bool bDuplicate = false;
				Frames.Add(Frame, &bDuplicate);
				if (bDuplicate)
				{
					Issue(TEXT("VAT.NotifyOverlap"), Path + TEXT(".AnimationNotifyFrame"),
						FString::Printf(TEXT("Several events use frame %d. Only the last can dispatch."), Frame));
				}

				const FGameplayTag Tag = Notify.AnimationNotifyTag;
				const FString TagPath = Path + TEXT(".AnimationNotifyTag");
				if (!Tag.IsValid() || !Registry.HasNotify(Tag))
				{
					Issue(TEXT("VAT.NotifyTagUnregistered"), TagPath, TEXT("Select a registered notify tag."));
					bUnknown = true;
					continue;
				}
				auto Matches = [Tag](const TArray<FFluxPrimeTagFact>& Tags, EFluxPrimeConfigRole Role)
				{
					return Tags.ContainsByPredicate([Tag, Role](const FFluxPrimeTagFact& Fact)
					{
						return Fact.Tag == Tag && (Fact.Role == Role || Fact.Role == EFluxPrimeConfigRole::Any);
					});
				};
				const bool bGameplay = Matches(Handlers.GameplayNotifyTags, EFluxPrimeConfigRole::Server);
				const bool bClientGameplay = Handlers.GameplayNotifyTags.ContainsByPredicate([Tag](const FFluxPrimeTagFact& Fact)
				{
					return Fact.Tag == Tag && Fact.Role == EFluxPrimeConfigRole::Client;
				});
				const bool bServerFX = Matches(Handlers.CosmeticNotifyTags, EFluxPrimeConfigRole::Server);
				const bool bClientFX = Matches(Handlers.CosmeticNotifyTags, EFluxPrimeConfigRole::Client);
				const bool bValidGameplay = bGameplay && Handlers.bServer && !bServerFX && !bClientFX;
				const bool bValidCosmetic = !bGameplay && (Handlers.bServer || Handlers.bClient)
					&& (!Handlers.bServer || bServerFX) && (!Handlers.bClient || bClientFX);
				if (bClientGameplay || (!bValidGameplay && !bValidCosmetic))
				{
					bUnknown = true;
					Issue(TEXT("VAT.NotifyRole"), TagPath, FString::Printf(
						TEXT("'%s' needs a server gameplay handler or cosmetic handlers on each playback role, without conflicts."),
						*Tag.ToString()));
				}
				if (bGameplay)
				{
					GameplayIndices.Add(Event);
					if (Frame == Start)
					{
						Issue(TEXT("VAT.FirstSample"), Path + TEXT(".AnimationNotifyFrame"),
							TEXT("First-sample suppression can skip this gameplay event."), EFluxPrimeDiagnosticSeverity::Warning);
					}
				}
			}

			// Compare actual dispatch order, preserving authored order for ties without editing the asset.
			GameplayIndices.StableSort([&Variant](int32 A, int32 B)
			{
				return Variant.Notifies[A].AnimationNotifyFrame < Variant.Notifies[B].AnimationNotifyFrame;
			});
			auto& Sequence = Gameplay.AddDefaulted_GetRef();
			TMap<FGameplayTag, int32> Counts;
			for (int32 Event : GameplayIndices)
			{
				const FGameplayTag Tag = Variant.Notifies[Event].AnimationNotifyTag;
				Sequence.Add(Tag);
				int32& Required = RequiredCounts.FindOrAdd(Tag);
				Required = FMath::Max(Required, ++Counts.FindOrAdd(Tag));
			}
			if (Sequence.Num() > Gameplay[Reference].Num()) Reference = Index;
		}

		const bool bGameplayState = !Gameplay[Reference].IsEmpty();
		if (Definition.bRerollOnLoop && (bUnknown || bGameplayState))
		{
			Issue(TEXT("VAT.RerollPolicy"), StateField + TEXT(".bRerollOnLoop"), TEXT("Loop reroll requires a proven cosmetic state."));
		}
		if (!bGameplayState) return;
		if (!Definition.AnimationForceNotify)
		{
			Issue(TEXT("VAT.GameplayForce"), StateField + TEXT(".AnimationForceNotify"),
				TEXT("Enable force notify so cell filtering cannot skip gameplay events."));
		}
		if (Variants.Num() > MAX_uint8 + 1)
		{
			Issue(TEXT("VAT.VariantOrdinal"), ListField, TEXT("Replicated gameplay supports ordinals 0 through 255."));
		}

		// A requirement can first appear in any variant. No single clip is necessarily complete.
		int64 RequiredTotal = 0;
		for (const auto& Pair : RequiredCounts) RequiredTotal += Pair.Value;
		for (int32 Index = 0; Index < Gameplay.Num(); ++Index)
		{
			const FString Path = FString::Printf(TEXT("%s[%d].Notifies"), *ListField, Index);
			if (Gameplay[Index].Num() < RequiredTotal)
			{
				TMap<FGameplayTag, int32> Counts;
				for (FGameplayTag Tag : Gameplay[Index]) ++Counts.FindOrAdd(Tag);
				for (const auto& Pair : RequiredCounts)
				{
					if (Counts.FindRef(Pair.Key) < Pair.Value)
					{
						Issue(TEXT("VAT.GameplayCoverage"), Path, FString::Printf(
							TEXT("Every variant requires %d occurrence(s) of '%s'."), Pair.Value, *Pair.Key.ToString()));
					}
				}
			}
			else if (Gameplay[Index] != Gameplay[Reference])
			{
				Issue(TEXT("VAT.GameplayCoverage"), Path,
					FString::Printf(TEXT("Match the gameplay event order of variant %d."), Reference));
			}
		}
	}
}

namespace
{
	FFluxPrimeSystemFacts CollectVATHandlers(const FFluxPrimeResolvedProfile& Context)
	{
		FFluxPrimeSystemFacts Handlers;
		const auto* Systems = GetSystemFragments(Context);
		if (!Systems) return Handlers;
		for (const auto& Fragment : *Systems)
		{
			const auto* Base = Fragment.GetPtr<FFluxPrimeBaseSystem>();
			if (!Base || (!Base->AvailableOnLocalServer && !Base->AvailableOnLocalClient)) continue;
			if (Base->GetOrderClass() == EFluxPrimeOrderClass::Animation)
			{
				Handlers.bServer |= Base->AvailableOnLocalServer;
				Handlers.bClient |= Base->AvailableOnLocalClient;
			}
			FFluxPrimeSystemFacts Facts;
			Base->GetConfigurationFacts(Facts);
			for (const auto& Fact : Facts.GameplayNotifyTags)
			{
				if ((Base->AvailableOnLocalServer && Fact.Role != EFluxPrimeConfigRole::Client)
					|| (Base->AvailableOnLocalClient && Fact.Role == EFluxPrimeConfigRole::Client))
				{
					Handlers.GameplayNotifyTags.Add(Fact);
				}
			}
			for (const auto& Fact : Facts.CosmeticNotifyTags)
			{
				auto AddRole = [&](EFluxPrimeConfigRole Role)
				{
					if (Fact.Role != Role && Fact.Role != EFluxPrimeConfigRole::Any) return;
					auto& Copy = Handlers.CosmeticNotifyTags.Add_GetRef(Fact);
					Copy.Role = Role;
				};
				if (Base->AvailableOnLocalServer) AddRole(EFluxPrimeConfigRole::Server);
				if (Base->AvailableOnLocalClient) AddRole(EFluxPrimeConfigRole::Client);
			}
		}
		return Handlers;
	}

	void ValidateVATMaterial(const UFluxPrimeBaseEntityConfiguration& Identity, const UFluxPrimeAnimationData& Asset,
		FFluxPrimeValidationReport& Report)
	{
		const UStaticMesh* Mesh = Identity.Mesh.LoadSynchronous();
		if (!Mesh) return;
		for (const FStaticMaterial& Slot : Mesh->GetStaticMaterials())
		{
			const UMaterialInterface* Material = Slot.MaterialInterface;
			if (!Material) continue;
			TArray<FMaterialParameterInfo> Parameters;
			TArray<FGuid> IDs;
			Material->GetAllScalarParameterInfo(Parameters, IDs);
			for (const auto& Parameter : Parameters)
			{
				if (Parameter.Name != AnimToTextureParamNames::SampleRate) continue;
				float Rate = 0.f;
				if (Material->GetScalarParameterValue(Parameter, Rate) &&
					(!FMath::IsFinite(Rate) || Rate <= 0.f || !FMath::IsNearlyEqual(Rate, Asset.SampleRate)))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.MaterialSampleRate"),
						FString::Printf(TEXT("%s SampleRate %g differs from material %s (%g)."),
							*Asset.GetName(), Asset.SampleRate, *Material->GetName(), Rate),
						EFluxPrimeValidationRole::Any, &Asset, TEXT("SampleRate"));
				}
			}
		}
	}

	void ValidateVATSystems(const FFluxPrimeResolvedProfile& Context, const TArray<const UFluxPrimeAnimationData*>& Assets,
		FFluxPrimeValidationReport& Report)
	{
		if (Assets.IsEmpty()) return;
		const bool bNeedsRows = Assets.ContainsByPredicate([](const UFluxPrimeAnimationData* Asset)
		{
			return Asset->DataAnimations.ContainsByPredicate([](const FFluxPrimeAnimationDefinition& State)
			{
				return UFluxPrimeAnimationData::GetEffectiveVariants(State).Num() > 1 || State.bRerollOnLoop;
			});
		});
		const auto* Systems = GetSystemFragments(Context);
		const auto* RateProperty = FindFProperty<FFloatProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("SourceFrameRate"));
		const auto* ConfigProperty = FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("DataTagConfig"));
		bool bFound = false;
		for (int32 Index = 0; Systems && Index < Systems->Num(); ++Index)
		{
			const auto* System = (*Systems)[Index].GetPtr<FFluxPrimeAnimationSystem>();
			if (!System || (!System->AvailableOnLocalServer && !System->AvailableOnLocalClient)) continue;
			bFound = true;
			const FString Path = FString::Printf(TEXT("SystemFragments[%d]"), Index);
			const float Rate = RateProperty ? RateProperty->GetPropertyValue_InContainer(System) : 0.f;
			for (const auto* Asset : Assets)
			{
				if (!FMath::IsFinite(Rate) || Rate <= 0.f || !FMath::IsNearlyEqual(Rate, Asset->SampleRate))
				{
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.SourceFrameRate"),
						FString::Printf(TEXT("%s.SourceFrameRate (%g) must match %s SampleRate (%g)."),
							*Path, Rate, *Asset->GetName(), Asset->SampleRate),
						EFluxPrimeValidationRole::Any, Context.SystemsConfiguration, Path + TEXT(".SourceFrameRate"));
				}
			}

			const auto* Config = ConfigProperty && ConfigProperty->Struct == FAnimationSystemDataTagConfig::StaticStruct()
				? ConfigProperty->ContainerPtrToValuePtr<FAnimationSystemDataTagConfig>(System) : nullptr;
			if (Config && Config->PlaybackRows.IsEmpty() && !bNeedsRows) continue;
			const FString RowsPath = Path + TEXT(".DataTagConfig.PlaybackRows");
			if (!Config || Config->PlaybackRows.Num() != 1)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.PlaybackRows"),
					TEXT("Variant playback requires exactly one set of playback bindings."),
					EFluxPrimeValidationRole::Any, Context.SystemsConfiguration, RowsPath);
				continue;
			}
			const auto& Rows = Config->PlaybackRows[0];
			if (!Rows.IsValid() || Rows.ActiveClipIndex.EntityDataTag == Config->EntityDataCellIdConfig.EntityDataTag ||
				Rows.ActiveClipIndex.EntityDataTag == Config->EntityDataRequestAnimationNotifyConfig.EntityDataTag)
			{
				Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.PlaybackBindings"),
					TEXT("Bind distinct active clip, restart serial, cycle and pending sample columns with their declared types."),
					EFluxPrimeValidationRole::Any, Context.SystemsConfiguration, RowsPath + TEXT("[0]"));
			}
		}
		if (bNeedsRows && !bFound)
		{
			Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.PlaybackRows"),
				TEXT("Enable an animation system with playback bindings for the linked variants."),
				EFluxPrimeValidationRole::Any, Context.SystemsConfiguration, TEXT("SystemFragments"));
		}
	}

	void ValidateDataConfigAgainstSchema(const FFluxPrimeDataConfig& Config, const FString& Path, const UObject* Owner,
		bool bServer, bool bClient, const UFluxPrimeDataStoreConfiguration* DataStore,
		EFluxPrimeValidationRole Role, FFluxPrimeValidationReport& Report);

	// The manager consumer walk covers active systems. Playback storage must also exist
	// on clients for server-only systems and in partially resolved authoring profiles.
	void ValidatePlaybackSchema(const FFluxPrimeResolvedProfile& Context, EFluxPrimeValidationRole Role,
		FFluxPrimeValidationReport& Report)
	{
		const auto* Systems = GetSystemFragments(Context);
		if (!Systems) return;
		for (int32 Index = 0; Index < Systems->Num(); ++Index)
		{
			const auto& Fragment = (*Systems)[Index];
			const auto* System = Fragment.GetPtr<FFluxPrimeAnimationSystem>();
			if (!System || (!System->AvailableOnLocalServer && !System->AvailableOnLocalClient)) continue;
			if (Context.ManagerConfiguration && Context.DataStoreIdentity && IsSystemActiveForRole(Fragment, Role)) continue;
			TArray<FFluxPrimeConsumerConfig> Consumers;
			const FString Path = FString::Printf(TEXT("SystemFragments[%d]"), Index);
			CollectDataConfigsFromStruct(Fragment.GetScriptStruct(), Fragment.GetMemory(), Path,
				true, true, Context.SystemsConfiguration, Consumers, 0);
			for (const auto& Consumer : Consumers)
			{
				if (Consumer.Path.StartsWith(Path + TEXT(".DataTagConfig.PlaybackRows[")))
				{
					ValidateDataConfigAgainstSchema(*Consumer.Config, Consumer.Path, Consumer.Owner,
						true, true, Context.DataStoreIdentity, Role, Report);
				}
			}
		}
	}

	void ValidateVAT(const FFluxPrimeResolvedProfile& Context, const UFluxPrimeEntityCatalogConfiguration* Catalog,
		const FFluxPrimeGlobalRegistry& Registry, TArray<const UFluxPrimeAnimationData*>& Assets,
		FFluxPrimeValidationReport& Report)
	{
		if (!Catalog) return;

		const auto Handlers = CollectVATHandlers(Context);
		TMap<const UFluxPrimeAnimationData*, TSet<FGameplayTag>> StatesByAsset;
		for (int32 Index = 0; Index < Catalog->ArchetypeEntityCatalog.Num(); ++Index)
		{
			const UFluxPrimeBaseEntityConfiguration* Identity = Catalog->ArchetypeEntityCatalog[Index].EntityIdentity;
			if (!Identity) continue;

			const UFluxPrimeAnimationData* AnimationData = ResolveAnimationData(Identity);
			if (!AnimationData) continue;
			ValidateVATMaterial(*Identity, *AnimationData, Report);

			if (!StatesByAsset.Contains(AnimationData))
			{
				Assets.Add(AnimationData);
				auto& Tags = StatesByAsset.Add(AnimationData);
				FFluxPrimeAnimationNotifyCompileResult Bake;
				FluxPrimeAnimationNotifyCompile::ValidateBake(*AnimationData, Index, Bake);
				for (const auto& Error : Bake.Errors)
				{
					const FName Code = Error.Field == TEXT("NumFrames") ? TEXT("VAT.NumFrames")
						: Error.Field == TEXT("SampleRate") ? TEXT("VAT.SampleRate") : TEXT("VAT.BakedRange");
					Report.Add(EFluxPrimeDiagnosticSeverity::Error, Code,
						FString::Printf(TEXT("%s %s: %s"), *AnimationData->GetName(), *Error.Field, *Error.Message),
						EFluxPrimeValidationRole::Any, AnimationData, Error.Field);
				}

				for (int32 Entry = 0; Entry < AnimationData->DataAnimations.Num(); ++Entry)
				{
					const FGameplayTag Tag = AnimationData->DataAnimations[Entry].StateTag;
					const FString Field = FString::Printf(TEXT("DataAnimations[%d].StateTag"), Entry);
					if (!Tag.IsValid() || !Registry.HasState(Tag))
					{
						Report.Add(EFluxPrimeDiagnosticSeverity::Error,
							Tag.IsValid() ? TEXT("VAT.StateTagUnregistered") : TEXT("VAT.StateTagEmpty"),
							FString::Printf(TEXT("%s %s requires a registered state (found '%s')."),
								*AnimationData->GetName(), *Field, *Tag.ToString()),
							EFluxPrimeValidationRole::Any, AnimationData, Field);
					}
					if (Tag.IsValid() && Tags.Contains(Tag))
					{
						Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("VAT.StateTagDuplicate"),
							FString::Printf(TEXT("%s %s repeats state '%s'. Keep one definition per state."),
								*AnimationData->GetName(), *Field, *Tag.ToString()),
							EFluxPrimeValidationRole::Any, AnimationData, Field);
					}
					if (Tag.IsValid()) Tags.Add(Tag);
					FluxPrimeVATValidation::ValidateVariants(*AnimationData, Entry, Registry, Handlers, Report);
				}
			}

			const auto& AuthoredTags = StatesByAsset.FindChecked(AnimationData);

			if (Identity->StateIdentity)
			{
				for (const FFluxPrimeStateDataEditor& StateData : Identity->StateIdentity->StateData)
				{
					if (!StateData.IdentityState.IsValid() || AuthoredTags.Contains(StateData.IdentityState)) continue;

					Report.Add(EFluxPrimeDiagnosticSeverity::Warning, TEXT("VAT.MissingStateMapping"),
						FString::Printf(TEXT("VAT %s has no clip for state '%s'."),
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
			if (!Consumer.Config) continue;
			ValidateDataConfigAgainstSchema(*Consumer.Config, Consumer.Path, Consumer.Owner,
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
	TArray<const UFluxPrimeAnimationData*> AnimationAssets;
	ValidateVAT(Context, Context.EntityCatalog, Registry, AnimationAssets, Report);
	ValidateVATSystems(Context, AnimationAssets, Report);
	ValidateDatastoreSchema(Context, Report);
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
	ValidatePlaybackSchema(Context, Role, Report);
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

	if (Identity->Size < 0 || Identity->Size > MaxPoolOrSize)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Draft.SizeRange"),
			FString::Printf(TEXT("The draft size %d is outside 0..%d."), Identity->Size, MaxPoolOrSize),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Size"),
			TEXT("Set Size between 1 and 32767."));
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

	const UFluxPrimeBaseEntityConfiguration* Identity = Entry.EntityIdentity;
	const FName ManagerDomain = ResolveManagerDomain(Context.ManagerConfiguration);
	const FFluxPrimeDomainDescriptor* ManagerDescriptor = !ManagerDomain.IsNone()
		? FFluxPrimeStateMachineRegistry::Get().FindDomain(ManagerDomain)
		: nullptr;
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

	if (Identity->Size < 1 || Identity->Size > MaxPoolOrSize)
	{
		Report.Add(EFluxPrimeDiagnosticSeverity::Error, TEXT("Catalog.SizeRange"),
			FString::Printf(TEXT("Size %d is outside 1..%d."), Identity->Size, MaxPoolOrSize),
			EFluxPrimeValidationRole::Any, Identity, TEXT("Size"),
			TEXT("Set Size between 1 and 32767."));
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
