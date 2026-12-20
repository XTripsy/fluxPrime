// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Authoring/FluxPrimeAssetFactory.h"
#include "Authoring/FluxPrimeAuthoringService.h"
#include "Engine/Texture2D.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "ObjectTools.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "Tests/FluxPrimeEditorTestUtils.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEntityConfigurationContractTest,
	"FluxPrime.Editor.Authoring.EntityConfigurationContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeEntityConfigurationContractTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("UFluxPrimeEntityConfiguration is concrete (non-abstract)"),
		UFluxPrimeEntityConfiguration::StaticClass()->HasAnyClassFlags(CLASS_Abstract));

	UPackage* TransientPkg = NewObject<UPackage>(nullptr,
		*FString::Printf(TEXT("/Temp/FluxPrimeCard12Contract_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)),
		RF_Transient);
	ON_SCOPE_EXIT
	{
		if (TransientPkg)
		{
			TransientPkg->MarkAsGarbage();
		}
	};

	UFluxPrimeEntityConfiguration* Entity = NewObject<UFluxPrimeEntityConfiguration>(TransientPkg);
	TestEqual(TEXT("Domain name is neutral (NAME_None)"), Entity->GetDomainName(), NAME_None);
	TestEqual(TEXT("Default BaseSpeed is 300.0f"), Entity->BaseSpeed, 300.0f);
	TestEqual(TEXT("Default BaseHealth is 100"), Entity->BaseHealth, 100);
	TestTrue(TEXT("AnimationData defaults to null"), Entity->AnimationData.IsNull());

	TArray<FFluxPrimeConfigReference> References;
	Entity->GetConfigurationReferences(References);
	TestEqual(TEXT("Exposes Mesh, State, and Animation reference slots"), References.Num(), 3);
	const FFluxPrimeConfigReference* AnimRef = References.FindByPredicate(
		[](const FFluxPrimeConfigReference& Ref)
		{
			return Ref.Slot == FName(TEXT("Animation"));
		});
	if (TestNotNull(TEXT("Animation reference slot is exposed"), AnimRef))
	{
		TestEqual(TEXT("Animation slot expects UFluxPrimeAnimationData"),
			AnimRef->ExpectedClass, FSoftClassPath(UFluxPrimeAnimationData::StaticClass()));
		TestFalse(TEXT("Animation slot is optional for neutral registration"), AnimRef->bRequiredForRegistration);
		TestFalse(TEXT("Animation slot starts unset"), AnimRef->Asset.IsValid());
	}

	UFluxPrimeAnimationData* Animation = NewObject<UFluxPrimeAnimationData>(TransientPkg, TEXT("VATAsset"));
	UFluxPrimeStateConfiguration* StateConfig = NewObject<UFluxPrimeStateConfiguration>(TransientPkg, TEXT("StateAsset"));

	FString Error;
	TestFalse(TEXT("Animation slot rejects incompatible asset types"),
		Entity->SetConfigurationReference(FName(TEXT("Animation")), StateConfig, Error));
	TestFalse(TEXT("Type mismatch reports an error"), Error.IsEmpty());
	TestTrue(TEXT("Rejected assignment leaves AnimationData unchanged"), Entity->AnimationData.IsNull());

	Error.Reset();
	TestTrue(TEXT("Animation slot accepts UFluxPrimeAnimationData"),
		Entity->SetConfigurationReference(FName(TEXT("Animation")), Animation, Error));
	TestEqual(TEXT("AnimationData updated to assigned asset"), Entity->AnimationData.Get(), Animation);

	TestTrue(TEXT("State slot delegates to base configuration"),
		Entity->SetConfigurationReference(FName(TEXT("State")), StateConfig, Error));
	TestEqual(TEXT("StateIdentity updated via base slot"), Entity->StateIdentity.Get(), StateConfig);

	const FGameplayTag IdleTag = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"), false);
	const FGameplayTag NotifyTag = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.Notify.SpawnVFX"), false);
	TestTrue(TEXT("Project Idle state tag resolves"), IdleTag.IsValid());
	TestTrue(TEXT("Project SpawnVFX notify tag resolves"), NotifyTag.IsValid());

	FFluxPrimeStateDataEditor StateEntry;
	StateEntry.IdentityState = IdleTag;
	StateConfig->StateData.Add(StateEntry);

	FFluxPrimeAnimationDefinition AnimDef;
	AnimDef.StateTag = IdleTag;
	FFluxPrimeAnimationNotify Notify;
	Notify.AnimationNotifyTag = NotifyTag;
	Notify.AnimationNotifyFrame = 4;
	AnimDef.Notifies.Add(Notify);
	Animation->DataAnimations.Add(AnimDef);

	FFluxPrimeGlobalTagSnapshot Snapshot;
	Entity->GetGlobalTags(Snapshot);
	TestTrue(TEXT("GetGlobalTags includes state tags from StateIdentity"), Snapshot.StateTags.Contains(IdleTag));
	TestTrue(TEXT("GetGlobalTags includes notify tags from AnimationData"), Snapshot.NotifyTags.Contains(NotifyTag));

	Error.Reset();
	TestTrue(TEXT("Animation slot accepts nullptr to clear assignment"),
		Entity->SetConfigurationReference(FName(TEXT("Animation")), nullptr, Error));
	TestTrue(TEXT("AnimationData cleared after nullptr assignment"), Entity->AnimationData.IsNull());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCreateDraftFallbackEntityConfigTest,
	"FluxPrime.Editor.Authoring.CreateDraftFallbackToEntityConfiguration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCreateDraftFallbackEntityConfigTest::RunTest(const FString& Parameters)
{
	UFluxPrimeEditorSettings* Settings = GetMutableDefault<UFluxPrimeEditorSettings>();
	if (!TestNotNull(TEXT("Editor settings CDO is available"), Settings))
	{
		return false;
	}

	const TSoftObjectPtr<UFluxPrimeBaseEntityConfiguration> SavedIdentityTemplate = Settings->IdentityTemplate;
	UPackage* TransientPkg = NewObject<UPackage>(nullptr,
		*FString::Printf(TEXT("/Temp/FluxPrimeCard12Draft_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)),
		RF_Transient);
	TransientPkg->AddToRoot();

	ON_SCOPE_EXIT
	{
		Settings->IdentityTemplate = SavedIdentityTemplate;
		if (TransientPkg)
		{
			TransientPkg->RemoveFromRoot();
			TransientPkg->MarkAsGarbage();
		}
	};

	// 1. Without a request template or configured domain template, CreateDraft falls back to UFluxPrimeEntityConfiguration.
	Settings->IdentityTemplate.Reset();

	for (const bool bCreateVAT : {false, true})
	{
		FFluxPrimeDraftRequest Request;
		Request.PackagePath = TEXT("/Game/FluxPrimeAutomation");
		Request.Name = TEXT("FallbackDraft_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Request.bCreateVAT = bCreateVAT;

		const FFluxPrimeAuthoringResult Result = FFluxPrimeAuthoringService::CreateDraft(Request);
		ON_SCOPE_EXIT
		{
			if (!Result.CreatedAssets.IsEmpty())
			{
				ObjectTools::DeleteObjectsUnchecked(Result.CreatedAssets);
			}
		};

		TestTrue(*FString::Printf(TEXT("Fallback draft creation succeeds (bCreateVAT=%d, Error=%s)"),
			bCreateVAT ? 1 : 0, *Result.Error), Result.bSucceeded);
		TestEqual(TEXT("Expected asset count created"), Result.CreatedAssets.Num(), bCreateVAT ? 7 : 2);

		UFluxPrimeBaseEntityConfiguration* BaseIdentity = nullptr;
		UFluxPrimeAnimationData* CreatedVAT = nullptr;
		UMaterialInstanceConstant* CreatedMI = nullptr;
		int32 CreatedTextureCount = 0;
		for (UObject* Asset : Result.CreatedAssets)
		{
			if (auto* Candidate = Cast<UFluxPrimeBaseEntityConfiguration>(Asset))
			{
				BaseIdentity = Candidate;
			}
			else if (auto* CandidateVAT = Cast<UFluxPrimeAnimationData>(Asset))
			{
				CreatedVAT = CandidateVAT;
			}
			else if (auto* CandidateMI = Cast<UMaterialInstanceConstant>(Asset))
			{
				CreatedMI = CandidateMI;
			}
			else if (Cast<UTexture2D>(Asset))
			{
				++CreatedTextureCount;
			}
		}

		if (TestNotNull(TEXT("Fallback identity asset created"), BaseIdentity))
		{
			TestEqual(TEXT("Fallback identity uses concrete UFluxPrimeEntityConfiguration"),
				BaseIdentity->GetClass(), UFluxPrimeEntityConfiguration::StaticClass());
			TestEqual(TEXT("Fallback identity has neutral domain"), BaseIdentity->GetDomainName(), NAME_None);
			TestEqual(TEXT("Fallback identity name assigned"), BaseIdentity->Identity, FName(*Request.Name));
			TestNotNull(TEXT("Fallback identity has StateIdentity assigned"), BaseIdentity->StateIdentity.Get());

			if (UFluxPrimeEntityConfiguration* ConcreteIdentity = Cast<UFluxPrimeEntityConfiguration>(BaseIdentity))
			{
				TestEqual(TEXT("Fallback identity preserves default BaseSpeed"), ConcreteIdentity->BaseSpeed, 300.0f);
				TestEqual(TEXT("Fallback identity preserves default BaseHealth"), ConcreteIdentity->BaseHealth, 100);
				if (bCreateVAT)
				{
					TestEqual(TEXT("Fallback draft wires AnimationData via Animation slot"),
						ConcreteIdentity->AnimationData.Get(), CreatedVAT);
					TestEqual(TEXT("Fallback draft creates 3 VAT textures"), CreatedTextureCount, 3);
					TestNotNull(TEXT("Fallback draft creates VAT MaterialInstance"), CreatedMI);
					if (TestNotNull(TEXT("CreatedVAT is valid"), CreatedVAT))
					{
						TestEqual(TEXT("CreatedVAT mode is Bone"), CreatedVAT->Mode, EAnimToTextureMode::Bone);
						TestNotNull(TEXT("CreatedVAT BonePositionTexture wired"), CreatedVAT->BonePositionTexture.Get());
						TestNotNull(TEXT("CreatedVAT BoneRotationTexture wired"), CreatedVAT->BoneRotationTexture.Get());
						TestNotNull(TEXT("CreatedVAT BoneWeightTexture wired"), CreatedVAT->BoneWeightTexture.Get());
						TestEqual(TEXT("CreatedVAT wires TargetMaterialInstances"), CreatedVAT->TargetMaterialInstances.Num(), 1);
						if (CreatedVAT->TargetMaterialInstances.Num() == 1)
						{
							TestEqual(TEXT("CreatedVAT TargetMaterialInstances[0] matches MI"),
								CreatedVAT->TargetMaterialInstances[0].Get(), CreatedMI);
						}
					}
				}
				else
				{
					TestTrue(TEXT("Fallback draft leaves AnimationData unset when bCreateVAT is false"),
						ConcreteIdentity->AnimationData.IsNull());
				}
			}
		}
	}

	// 2. When a registered domain template is configured in settings, the domain default still takes precedence.
	{
		FluxPrimeEditorTest::FScopedEditorTestDomain DomainScope;
		UFluxPrimeEditorTestIdentity* DomainTemplate = NewObject<UFluxPrimeEditorTestIdentity>(TransientPkg);
		Settings->IdentityTemplate = TSoftObjectPtr<UFluxPrimeBaseEntityConfiguration>(DomainTemplate);

		FFluxPrimeDraftRequest Request;
		Request.PackagePath = TEXT("/Game/FluxPrimeAutomation");
		Request.Name = TEXT("DomainPrecedence_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Request.bCreateVAT = false;

		const FFluxPrimeAuthoringResult Result = FFluxPrimeAuthoringService::CreateDraft(Request);
		ON_SCOPE_EXIT
		{
			if (!Result.CreatedAssets.IsEmpty())
			{
				ObjectTools::DeleteObjectsUnchecked(Result.CreatedAssets);
			}
		};

		TestTrue(*FString::Printf(TEXT("Domain-template draft creation succeeds (%s)"), *Result.Error), Result.bSucceeded);
		UFluxPrimeBaseEntityConfiguration* CreatedIdentity = nullptr;
		for (UObject* Asset : Result.CreatedAssets)
		{
			if (auto* Candidate = Cast<UFluxPrimeBaseEntityConfiguration>(Asset))
			{
				CreatedIdentity = Candidate;
				break;
			}
		}
		if (TestNotNull(TEXT("Domain-template identity created"), CreatedIdentity))
		{
			TestEqual(TEXT("Registered domain default takes precedence over neutral fallback"),
				CreatedIdentity->GetClass(), UFluxPrimeEditorTestIdentity::StaticClass());
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEntityFactoryCreateNewTest,
	"FluxPrime.Editor.Authoring.EntityFactoryCreateNew",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeEntityFactoryCreateNewTest::RunTest(const FString& Parameters)
{
	UFluxPrimeEditorSettings* Settings = GetMutableDefault<UFluxPrimeEditorSettings>();
	if (!TestNotNull(TEXT("Editor settings CDO is available"), Settings))
	{
		return false;
	}

	const TMap<TSoftClassPtr<UObject>, TSoftObjectPtr<UObject>> SavedTemplates = Settings->AssetTemplates;
	UPackage* TransientPkg = NewObject<UPackage>(nullptr,
		*FString::Printf(TEXT("/Temp/FluxPrimeCard12Factory_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)),
		RF_Transient);
	TransientPkg->AddToRoot();

	ON_SCOPE_EXIT
	{
		Settings->AssetTemplates = SavedTemplates;
		if (TransientPkg)
		{
			TransientPkg->RemoveFromRoot();
			TransientPkg->MarkAsGarbage();
		}
	};

	Settings->AssetTemplates.Remove(TSoftClassPtr<UObject>(UFluxPrimeEntityConfiguration::StaticClass()));

	UFluxPrimeEntityFactory* Factory = NewObject<UFluxPrimeEntityFactory>();
	TestEqual(TEXT("UFluxPrimeEntityFactory targets concrete UFluxPrimeEntityConfiguration"),
		Factory->GetSupportedClass(), UFluxPrimeEntityConfiguration::StaticClass());
	TestFalse(TEXT("Factory SupportedClass is not abstract"),
		Factory->GetSupportedClass()->HasAnyClassFlags(CLASS_Abstract));
	TestEqual(TEXT("Factory display name remains Entity Data"),
		Factory->GetDisplayName().ToString(), FString(TEXT("Entity Data")));

	UObject* CreatedObj = Factory->FactoryCreateNew(
		UFluxPrimeEntityConfiguration::StaticClass(),
		TransientPkg,
		FName(TEXT("CreatedEntityConfig")),
		RF_Public | RF_Standalone,
		nullptr,
		GWarn);

	UFluxPrimeEntityConfiguration* Created = Cast<UFluxPrimeEntityConfiguration>(CreatedObj);
	if (TestNotNull(TEXT("FactoryCreateNew produces UFluxPrimeEntityConfiguration"), Created))
	{
		TestEqual(TEXT("Created object has exact UFluxPrimeEntityConfiguration class"),
			Created->GetClass(), UFluxPrimeEntityConfiguration::StaticClass());
		TestTrue(TEXT("Created asset is transactional"), Created->HasAnyFlags(RF_Transactional));
		TestEqual(TEXT("Created asset has neutral domain"), Created->GetDomainName(), NAME_None);
		TestEqual(TEXT("Created asset has default BaseSpeed"), Created->BaseSpeed, 300.0f);
		TestEqual(TEXT("Created asset has default BaseHealth"), Created->BaseHealth, 100);
	}

	TestNull(TEXT("FactoryCreateNew rejects abstract UFluxPrimeBaseEntityConfiguration"),
		Factory->FactoryCreateNew(
			UFluxPrimeBaseEntityConfiguration::StaticClass(),
			TransientPkg,
			FName(TEXT("AbstractEntityConfig")),
			RF_Transient,
			nullptr,
			GWarn));

	TestNull(TEXT("FactoryCreateNew rejects null class"),
		Factory->FactoryCreateNew(nullptr, TransientPkg, FName(TEXT("NullEntityConfig")), RF_Transient, nullptr, GWarn));

	// Verify AssetTemplates cloning works for UFluxPrimeEntityConfiguration.
	UFluxPrimeEntityConfiguration* Template = NewObject<UFluxPrimeEntityConfiguration>(TransientPkg, TEXT("EntityTemplate"));
	Template->BaseSpeed = 450.0f;
	Template->BaseHealth = 250;
	Settings->AssetTemplates.Add(
		TSoftClassPtr<UObject>(UFluxPrimeEntityConfiguration::StaticClass()),
		TSoftObjectPtr<UObject>(Template));

	UFluxPrimeEntityConfiguration* Cloned = Cast<UFluxPrimeEntityConfiguration>(
		Factory->FactoryCreateNew(
			UFluxPrimeEntityConfiguration::StaticClass(),
			TransientPkg,
			FName(TEXT("ClonedEntityConfig")),
			RF_Transient,
			nullptr,
			GWarn));
	if (TestNotNull(TEXT("FactoryCreateNew clones configured AssetTemplates entry"), Cloned))
	{
		TestEqual(TEXT("Cloned asset inherits template BaseSpeed"), Cloned->BaseSpeed, 450.0f);
		TestEqual(TEXT("Cloned asset inherits template BaseHealth"), Cloned->BaseHealth, 250);
	}

	return true;
}

#endif
