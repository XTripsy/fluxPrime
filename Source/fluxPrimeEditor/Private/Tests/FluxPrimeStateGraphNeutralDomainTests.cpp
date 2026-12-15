// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Audit/FluxPrimeAssetAuditCommandlet.h"
#include "Dom/JsonObject.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseState.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/FluxPrimeEditorTestUtils.h"
#include "Tests/FluxPrimeValidationDecouplingTestTypes.h"
#include "Workbench/FluxPrimeStateGraphModel.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeStateGraphNeutralDomainModelTest,
	"FluxPrime.Editor.StateGraph.NeutralDomainModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeStateGraphNeutralDomainModelTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FScopedEditorTestDomain EditorDomainScope;
	FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();

	const FName TestOwner(TEXT("Card04StateGraphNeutralOwner"));
	const FName AcceptNeutralDomain(TEXT("Card04AcceptNeutralNoOwnWrapper"));
	const FName StrictDomain(TEXT("Card04StrictNoNeutral"));
	const FName StrictNoWrapperDomain(TEXT("Card04StrictNoWrapper"));

	ON_SCOPE_EXIT
	{
		Registry.UnregisterOwner(TestOwner);
	};

	const UScriptStruct* const NeutralStateStruct = FFluxPrimeDecouplingNeutralState::StaticStruct();
	const UScriptStruct* const NeutralCondStruct = FFluxPrimeDecouplingNeutralTransition::StaticStruct();
	const UScriptStruct* const NeutralWrapperStruct = FFluxPrimeDecouplingNeutralWrapper::StaticStruct();
	const UScriptStruct* const DomainOnlyStateStruct = FFluxPrimeDecouplingDomainState::StaticStruct();
	const UScriptStruct* const DomainOnlyCondStruct = FFluxPrimeDecouplingDomainTransition::StaticStruct();
	const UScriptStruct* const DomainOnlyWrapperStruct = FFluxPrimeDecouplingDomainWrapper::StaticStruct();

	// Register neutral (NAME_None) state, condition, and default transition wrapper.
	{
		FFluxPrimeRegisteredStateType NeutralState;
		NeutralState.OwnerModule = TestOwner;
		NeutralState.DomainName = NAME_None;
		NeutralState.GetStruct = &FFluxPrimeDecouplingNeutralState::StaticStruct;
		Registry.RegisterState(NeutralState);

		FFluxPrimeRegisteredTransitionType NeutralCond;
		NeutralCond.OwnerModule = TestOwner;
		NeutralCond.DomainName = NAME_None;
		NeutralCond.GetStruct = &FFluxPrimeDecouplingNeutralTransition::StaticStruct;
		Registry.RegisterTransition(NeutralCond);

		FFluxPrimeRegisteredTransitionWrapperType NeutralWrapper;
		NeutralWrapper.OwnerModule = TestOwner;
		NeutralWrapper.DomainName = NAME_None;
		NeutralWrapper.GetStruct = &FFluxPrimeDecouplingNeutralWrapper::StaticStruct;
		NeutralWrapper.bDefaultWrapper = true;
		Registry.RegisterTransitionWrapper(NeutralWrapper);
	}

	// Register domain accepting neutral states with no transition wrapper of its own.
	{
		FFluxPrimeDomainDescriptor AcceptDesc;
		AcceptDesc.Domain = AcceptNeutralDomain;
		AcceptDesc.OwnerModule = TestOwner;
		AcceptDesc.bAcceptsNeutralStates = true;
		Registry.RegisterDomain(MoveTemp(AcceptDesc));
	}

	// Register strict opt-out domain (bAcceptsNeutralStates = false) with its own state/condition/wrapper.
	{
		FFluxPrimeDomainDescriptor StrictDesc;
		StrictDesc.Domain = StrictDomain;
		StrictDesc.OwnerModule = TestOwner;
		StrictDesc.bAcceptsNeutralStates = false;
		Registry.RegisterDomain(MoveTemp(StrictDesc));

		FFluxPrimeRegisteredStateType StrictState;
		StrictState.OwnerModule = TestOwner;
		StrictState.DomainName = StrictDomain;
		StrictState.GetStruct = &FFluxPrimeDecouplingDomainState::StaticStruct;
		Registry.RegisterState(StrictState);

		FFluxPrimeRegisteredTransitionType StrictCond;
		StrictCond.OwnerModule = TestOwner;
		StrictCond.DomainName = StrictDomain;
		StrictCond.GetStruct = &FFluxPrimeDecouplingDomainTransition::StaticStruct;
		Registry.RegisterTransition(StrictCond);

		FFluxPrimeRegisteredTransitionWrapperType StrictWrapper;
		StrictWrapper.OwnerModule = TestOwner;
		StrictWrapper.DomainName = StrictDomain;
		StrictWrapper.GetStruct = &FFluxPrimeDecouplingDomainWrapper::StaticStruct;
		StrictWrapper.bDefaultWrapper = true;
		Registry.RegisterTransitionWrapper(StrictWrapper);
	}

	// Register strict opt-out domain with its own state/condition but no wrapper (must not fall back to neutral).
	{
		FFluxPrimeDomainDescriptor StrictNoWrapperDesc;
		StrictNoWrapperDesc.Domain = StrictNoWrapperDomain;
		StrictNoWrapperDesc.OwnerModule = TestOwner;
		StrictNoWrapperDesc.bAcceptsNeutralStates = false;
		Registry.RegisterDomain(MoveTemp(StrictNoWrapperDesc));

		FFluxPrimeRegisteredStateType StrictState;
		StrictState.OwnerModule = TestOwner;
		StrictState.DomainName = StrictNoWrapperDomain;
		StrictState.GetStruct = &FFluxPrimeDecouplingDomainState::StaticStruct;
		Registry.RegisterState(StrictState);

		FFluxPrimeRegisteredTransitionType StrictCond;
		StrictCond.OwnerModule = TestOwner;
		StrictCond.DomainName = StrictNoWrapperDomain;
		StrictCond.GetStruct = &FFluxPrimeDecouplingDomainTransition::StaticStruct;
		Registry.RegisterTransition(StrictCond);
	}

	const FGameplayTag IdleTag = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"), false);
	const FGameplayTag WalkTag = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"), false);
	const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead"), false);

	// 1. Neutral model (NAME_None) preserves NAME_None and supports neutral states/conditions/wrapper only.
	{
		UFluxPrimeStateConfiguration* NeutralConfig = NewObject<UFluxPrimeStateConfiguration>();
		FFluxPrimeStateGraphModel NeutralModel(NeutralConfig, NAME_None);
		FString Error;

		TestEqual(TEXT("Neutral model preserves NAME_None domain"), NeutralModel.GetDomainName(), NAME_None);

		TestTrue(TEXT("Neutral state supported on NAME_None"),
			FFluxPrimeStateGraphModel::IsStateTypeSupported(NAME_None, NeutralStateStruct));
		TestFalse(TEXT("Domain-only state rejected on NAME_None"),
			FFluxPrimeStateGraphModel::IsStateTypeSupported(NAME_None, DomainOnlyStateStruct));
		TestFalse(TEXT("Null state rejected on NAME_None"),
			FFluxPrimeStateGraphModel::IsStateTypeSupported(NAME_None, nullptr));

		TestTrue(TEXT("Neutral condition supported on NAME_None"),
			FFluxPrimeStateGraphModel::IsConditionTypeSupported(NAME_None, NeutralCondStruct));
		TestFalse(TEXT("Domain-only condition rejected on NAME_None"),
			FFluxPrimeStateGraphModel::IsConditionTypeSupported(NAME_None, DomainOnlyCondStruct));
		TestFalse(TEXT("Null condition rejected on NAME_None"),
			FFluxPrimeStateGraphModel::IsConditionTypeSupported(NAME_None, nullptr));

		TestEqual(TEXT("AddState rejects domain-only state on NAME_None"),
			NeutralModel.AddState(IdleTag, DomainOnlyStateStruct, Error), INDEX_NONE);
		TestTrue(TEXT("Error labels NAME_None as neutral rather than None"),
			Error.Contains(TEXT("neutral")));

		TestEqual(TEXT("AddState accepts neutral state on NAME_None"),
			NeutralModel.AddState(IdleTag, NeutralStateStruct, Error), 0);
		TestEqual(TEXT("AddState adds second neutral state"),
			NeutralModel.AddState(WalkTag, NeutralStateStruct, Error), 1);

		TestEqual(TEXT("AddTransition rejects domain-only condition on NAME_None"),
			NeutralModel.AddTransition(0, IdleTag, WalkTag, DomainOnlyCondStruct, Error), INDEX_NONE);
		TestEqual(TEXT("AddTransition accepts neutral condition on NAME_None"),
			NeutralModel.AddTransition(0, IdleTag, WalkTag, NeutralCondStruct, Error), 0);
		TestEqual(TEXT("AddTransition instantiates neutral default wrapper"),
			NeutralConfig->StateData[0].Transition.GetScriptStruct(), NeutralWrapperStruct);

		TestEqual(TEXT("Second neutral transition appended"),
			NeutralModel.AddTransition(0, IdleTag, DeadTag, NeutralCondStruct, Error), 1);
		TestTrue(TEXT("MoveTransitionPriority succeeds on NAME_None"),
			NeutralModel.MoveTransitionPriority(0, 0, 1, Error));
		TestTrue(TEXT("RetypeTransition accepts neutral condition on NAME_None"),
			NeutralModel.RetypeTransition(0, 0, NeutralCondStruct, Error));
		TestFalse(TEXT("RetypeTransition rejects domain-only condition on NAME_None"),
			NeutralModel.RetypeTransition(0, 0, DomainOnlyCondStruct, Error));
		TestTrue(TEXT("RemoveTransition succeeds on NAME_None"),
			NeutralModel.RemoveTransition(0, 1, Error));
		TestEqual(TEXT("One transition remains"), NeutralModel.NumTransitions(0), 1);
		TestTrue(TEXT("RemoveState succeeds on NAME_None"),
			NeutralModel.RemoveState(1, Error));
		TestEqual(TEXT("One state remains"), NeutralModel.NumStates(), 1);
	}

	// 2. Active accepting domain with no wrapper inherits neutral states, conditions, and default wrapper.
	{
		UFluxPrimeStateConfiguration* AcceptConfig = NewObject<UFluxPrimeStateConfiguration>();
		FFluxPrimeStateGraphModel AcceptModel(AcceptConfig, AcceptNeutralDomain);
		FString Error;

		TestTrue(TEXT("Accepting domain supports neutral state"),
			FFluxPrimeStateGraphModel::IsStateTypeSupported(AcceptNeutralDomain, NeutralStateStruct));
		TestTrue(TEXT("Accepting domain supports neutral condition"),
			FFluxPrimeStateGraphModel::IsConditionTypeSupported(AcceptNeutralDomain, NeutralCondStruct));

		TestEqual(TEXT("AddState adds neutral state under accepting domain"),
			AcceptModel.AddState(IdleTag, NeutralStateStruct, Error), 0);
		TestEqual(TEXT("AddTransition falls back to neutral default wrapper"),
			AcceptModel.AddTransition(0, IdleTag, WalkTag, NeutralCondStruct, Error), 0);
		TestEqual(TEXT("Neutral default wrapper instantiated for accepting domain without own wrapper"),
			AcceptConfig->StateData[0].Transition.GetScriptStruct(), NeutralWrapperStruct);
	}

	// 3. Active accepting domain WITH its own default wrapper accepts neutral entries but prefers own wrapper.
	{
		UFluxPrimeStateConfiguration* EditorConfig = NewObject<UFluxPrimeStateConfiguration>();
		FFluxPrimeStateGraphModel EditorModel(EditorConfig, FluxPrimeEditorTest::EditorTestDomainName);
		FString Error;

		TestTrue(TEXT("EditorTest domain accepts neutral state alongside domain states"),
			FFluxPrimeStateGraphModel::IsStateTypeSupported(
				FluxPrimeEditorTest::EditorTestDomainName, NeutralStateStruct));
		TestTrue(TEXT("EditorTest domain accepts neutral condition alongside domain conditions"),
			FFluxPrimeStateGraphModel::IsConditionTypeSupported(
				FluxPrimeEditorTest::EditorTestDomainName, NeutralCondStruct));

		TestEqual(TEXT("EditorTest accepts neutral state"),
			EditorModel.AddState(IdleTag, NeutralStateStruct, Error), 0);
		TestEqual(TEXT("EditorTest accepts neutral condition"),
			EditorModel.AddTransition(0, IdleTag, WalkTag, NeutralCondStruct, Error), 0);
		const UScriptStruct* const EditorTestWrapperStruct = FFluxPrimeEditorTestTransitionWrapper::StaticStruct();
		TestEqual(TEXT("EditorTest prefers its own default transition wrapper over neutral fallback"),
			EditorConfig->StateData[0].Transition.GetScriptStruct(),
			EditorTestWrapperStruct);
	}

	// 4. Strict domain (bAcceptsNeutralStates = false) rejects neutral states, conditions, and wrapper fallback.
	{
		UFluxPrimeStateConfiguration* StrictConfig = NewObject<UFluxPrimeStateConfiguration>();
		FFluxPrimeStateGraphModel StrictModel(StrictConfig, StrictDomain);
		FString Error;

		TestFalse(TEXT("Strict domain rejects neutral state"),
			FFluxPrimeStateGraphModel::IsStateTypeSupported(StrictDomain, NeutralStateStruct));
		TestFalse(TEXT("Strict domain rejects neutral condition"),
			FFluxPrimeStateGraphModel::IsConditionTypeSupported(StrictDomain, NeutralCondStruct));
		TestTrue(TEXT("Strict domain accepts own state"),
			FFluxPrimeStateGraphModel::IsStateTypeSupported(StrictDomain, DomainOnlyStateStruct));
		TestTrue(TEXT("Strict domain accepts own condition"),
			FFluxPrimeStateGraphModel::IsConditionTypeSupported(StrictDomain, DomainOnlyCondStruct));

		TestEqual(TEXT("Strict AddState rejects neutral state"),
			StrictModel.AddState(IdleTag, NeutralStateStruct, Error), INDEX_NONE);
		TestEqual(TEXT("Strict AddState accepts own state"),
			StrictModel.AddState(IdleTag, DomainOnlyStateStruct, Error), 0);
		TestEqual(TEXT("Strict AddTransition rejects neutral condition"),
			StrictModel.AddTransition(0, IdleTag, WalkTag, NeutralCondStruct, Error), INDEX_NONE);
		TestEqual(TEXT("Strict AddTransition accepts own condition and own wrapper"),
			StrictModel.AddTransition(0, IdleTag, WalkTag, DomainOnlyCondStruct, Error), 0);
		TestEqual(TEXT("Strict domain uses its own wrapper"),
			StrictConfig->StateData[0].Transition.GetScriptStruct(), DomainOnlyWrapperStruct);

		UFluxPrimeStateConfiguration* StrictNoWrapConfig = NewObject<UFluxPrimeStateConfiguration>();
		FFluxPrimeStateGraphModel StrictNoWrapModel(StrictNoWrapConfig, StrictNoWrapperDomain);
		TestEqual(TEXT("StrictNoWrapper adds own state"),
			StrictNoWrapModel.AddState(IdleTag, DomainOnlyStateStruct, Error), 0);
		TestEqual(TEXT("StrictNoWrapper rejects AddTransition instead of borrowing neutral wrapper"),
			StrictNoWrapModel.AddTransition(0, IdleTag, WalkTag, DomainOnlyCondStruct, Error), INDEX_NONE);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAuditDynamicPluginModuleDiscoveryTest,
	"FluxPrime.Editor.Audit.DynamicPluginModuleDiscovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeAuditDynamicPluginModuleDiscoveryTest::RunTest(const FString& Parameters)
{
	// 1. Live IPluginManager discovery resolves fluxPrime modules (and any enabled dependent plugin modules).
	{
		const TSet<FString> LiveModules = UFluxPrimeAssetAuditCommandlet::DiscoverPluginModules();
		TestTrue(TEXT("Live discovery includes fluxPrime runtime module"),
			LiveModules.Contains(TEXT("fluxPrime")));
		TestTrue(TEXT("Live discovery includes fluxPrimeEditor module"),
			LiveModules.Contains(TEXT("fluxPrimeEditor")));
		TestTrue(TEXT("Live discovery includes fluxPrimeCrowds while enabled"),
			LiveModules.Contains(TEXT("fluxPrimeCrowds")));

		TestFalse(TEXT("Live discovery excludes Engine module"),
			LiveModules.Contains(TEXT("Engine")));
		TestFalse(TEXT("Live discovery excludes CoreUObject module"),
			LiveModules.Contains(TEXT("CoreUObject")));
		TestFalse(TEXT("Live discovery excludes unrelated host module"),
			LiveModules.Contains(TEXT("Carnifall")));

		TestEqual(TEXT("Empty root plugin name returns no modules"),
			UFluxPrimeAssetAuditCommandlet::DiscoverPluginModules(TEXT("")).Num(), 0);
		TestEqual(TEXT("Unknown root plugin name returns no modules"),
			UFluxPrimeAssetAuditCommandlet::DiscoverPluginModules(TEXT("NonExistentFluxPrimePluginCard04")).Num(), 0);
	}

	// 2. Pure descriptor-graph resolver handles direct, transitive, case-insensitive, and unrelated plugins.
	{
		TArray<FFluxPrimeAuditPluginInfo> SyntheticPlugins;

		FFluxPrimeAuditPluginInfo CorePlugin;
		CorePlugin.PluginName = TEXT("fluxPrime");
		CorePlugin.ModuleNames = {TEXT("fluxPrime"), TEXT("fluxPrimeEditor")};
		SyntheticPlugins.Add(MoveTemp(CorePlugin));

		FFluxPrimeAuditPluginInfo CrowdsPlugin;
		CrowdsPlugin.PluginName = TEXT("fluxPrimeCrowds");
		CrowdsPlugin.ModuleNames = {TEXT("fluxPrimeCrowds")};
		CrowdsPlugin.EnabledPluginDependencies = {TEXT("fluxPrime")};
		SyntheticPlugins.Add(MoveTemp(CrowdsPlugin));

		FFluxPrimeAuditPluginInfo PedestrianPlugin;
		PedestrianPlugin.PluginName = TEXT("fluxPrimePedestrian");
		PedestrianPlugin.ModuleNames = {TEXT("fluxPrimePedestrian"), TEXT("fluxPrimePedestrianEditor")};
		PedestrianPlugin.EnabledPluginDependencies = {TEXT("FluxPrime")};
		SyntheticPlugins.Add(MoveTemp(PedestrianPlugin));

		FFluxPrimeAuditPluginInfo TransitiveAddon;
		TransitiveAddon.PluginName = TEXT("CarnifallCrowdsExt");
		TransitiveAddon.ModuleNames = {TEXT("CarnifallCrowdsExt")};
		TransitiveAddon.EnabledPluginDependencies = {TEXT("fluxPrimeCrowds")};
		SyntheticPlugins.Add(MoveTemp(TransitiveAddon));

		FFluxPrimeAuditPluginInfo UnrelatedPlugin;
		UnrelatedPlugin.PluginName = TEXT("OtherUnrelatedPlugin");
		UnrelatedPlugin.ModuleNames = {TEXT("OtherUnrelatedRuntime")};
		UnrelatedPlugin.EnabledPluginDependencies = {TEXT("Niagara")};
		SyntheticPlugins.Add(MoveTemp(UnrelatedPlugin));

		const TSet<FString> Discovered =
			UFluxPrimeAssetAuditCommandlet::CollectPluginModulesFromInfo(SyntheticPlugins, TEXT("fluxPrime"));

		TestEqual(TEXT("Discovered exact count of core + direct + transitive dependent modules"),
			Discovered.Num(), 6);
		TestTrue(TEXT("Includes fluxPrime"), Discovered.Contains(TEXT("fluxPrime")));
		TestTrue(TEXT("Includes fluxPrimeEditor"), Discovered.Contains(TEXT("fluxPrimeEditor")));
		TestTrue(TEXT("Includes direct dependent fluxPrimeCrowds"), Discovered.Contains(TEXT("fluxPrimeCrowds")));
		TestTrue(TEXT("Includes case-insensitive dependent fluxPrimePedestrian"),
			Discovered.Contains(TEXT("fluxPrimePedestrian")));
		TestTrue(TEXT("Includes editor module of dependent plugin"),
			Discovered.Contains(TEXT("fluxPrimePedestrianEditor")));
		TestTrue(TEXT("Includes transitive dependent CarnifallCrowdsExt"),
			Discovered.Contains(TEXT("CarnifallCrowdsExt")));
		TestFalse(TEXT("Excludes unrelated plugin module"),
			Discovered.Contains(TEXT("OtherUnrelatedRuntime")));
	}

	// 3. End-to-end Redirects audit recognizes discovered plugin modules and reports clean external diagnostics.
	{
		const FString TempDir = FPaths::Combine(
			FPlatformProcess::UserTempDir(),
			FString::Printf(TEXT("FluxPrimeCard04Audit_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		IFileManager::Get().MakeDirectory(*TempDir, true);

		ON_SCOPE_EXIT
		{
			IFileManager::Get().DeleteDirectory(*TempDir, /*RequireExists=*/false, /*Tree=*/true);
		};

		const FString TempIniPath = FPaths::Combine(TempDir, TEXT("TestRedirects.ini"));
		const FString IniContent = TEXT(
			"[CoreRedirects]\n"
			"+StructRedirects=(OldName=\"/Script/fluxPrime.OldCard04State\",NewName=\"/Script/fluxPrime.FluxPrimeBaseState\")\n"
			"+StructRedirects=(OldName=\"/Script/fluxPrime.OldCard04Missing\",NewName=\"/Script/fluxPrime.MissingCard04Target\")\n"
			"+ClassRedirects=(OldName=\"/Script/Engine.OldCard04External\",NewName=\"/Script/Engine.Actor\")\n");

		TestTrue(TEXT("Wrote temporary redirects ini"),
			FFileHelper::SaveStringToFile(IniContent, *TempIniPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));

		const int32 ExitCode = UFluxPrimeAssetAuditCommandlet::AuditRedirectsFile(TempDir, TempIniPath);
		TestEqual(TEXT("AuditRedirectsFile succeeded"), ExitCode, 0);

		const FString ReportPath = FPaths::Combine(TempDir, TEXT("redirects.json"));
		FString ReportText;
		TestTrue(TEXT("redirects.json was written"), FFileHelper::LoadFileToString(ReportText, *ReportPath));

		TSharedPtr<FJsonObject> ReportJson;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ReportText);
		TestTrue(TEXT("redirects.json parsed cleanly"), FJsonSerializer::Deserialize(Reader, ReportJson) && ReportJson.IsValid());
		if (!ReportJson.IsValid())
		{
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* PluginModulesJson = nullptr;
		TestTrue(TEXT("Report records discovered plugin_modules"),
			ReportJson->TryGetArrayField(TEXT("plugin_modules"), PluginModulesJson) && PluginModulesJson != nullptr);
		if (PluginModulesJson)
		{
			TSet<FString> ReportedModules;
			for (const TSharedPtr<FJsonValue>& Val : *PluginModulesJson)
			{
				if (Val.IsValid()) ReportedModules.Add(Val->AsString());
			}
			TestTrue(TEXT("Reported plugin_modules contains fluxPrime"), ReportedModules.Contains(TEXT("fluxPrime")));
			TestTrue(TEXT("Reported plugin_modules contains fluxPrimeEditor"), ReportedModules.Contains(TEXT("fluxPrimeEditor")));
		}

		const TArray<TSharedPtr<FJsonValue>>* EntriesJson = nullptr;
		TestTrue(TEXT("Report has 3 entries"),
			ReportJson->TryGetArrayField(TEXT("entries"), EntriesJson) && EntriesJson != nullptr && EntriesJson->Num() == 3);
		if (EntriesJson && EntriesJson->Num() == 3)
		{
			const TSharedPtr<FJsonObject> Entry0 = (*EntriesJson)[0]->AsObject();
			const TSharedPtr<FJsonObject> Entry1 = (*EntriesJson)[1]->AsObject();
			const TSharedPtr<FJsonObject> Entry2 = (*EntriesJson)[2]->AsObject();

			TestEqual(TEXT("Valid fluxPrime redirect resolves as ok"),
				Entry0->GetStringField(TEXT("status")), FString(TEXT("ok")));
			TestEqual(TEXT("Missing target inside discovered fluxPrime module resolves as missing_target"),
				Entry1->GetStringField(TEXT("status")), FString(TEXT("missing_target")));
			TestEqual(TEXT("External Engine redirect resolves as unchecked_external"),
				Entry2->GetStringField(TEXT("status")), FString(TEXT("unchecked_external")));

			const FString ExternalDetail = Entry2->GetStringField(TEXT("detail"));
			TestTrue(TEXT("External diagnostic names the external module and dynamic plugin scope"),
				ExternalDetail.Contains(TEXT("Engine")) &&
				ExternalDetail.Contains(TEXT("fluxPrime and its enabled dependent plugins")));
			TestFalse(TEXT("External diagnostic does not hardcode fluxPrimeCrowds"),
				ExternalDetail.Contains(TEXT("fluxPrimeCrowds")));
		}
	}

	return true;
}

#endif
