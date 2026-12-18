#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Workbench/FluxPrimeWorkbenchSession.h"
#include "Tests/FluxPrimeEditorTestUtils.h"
#include "Tests/FluxPrimeSessionTestIdentity.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNoGlobalDataConfigLayoutTest,
	"FluxPrime.Editor.Session.NoGlobalDataConfigLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNoGlobalDataConfigLayoutTest::RunTest(const FString& Parameters)
{
	FPropertyEditorModule& PropertyModule =
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	const FCustomPropertyTypeLayoutMap NoInstanceLayouts;
	TestFalse(TEXT("Standalone editors render native FFluxPrimeDataConfig rows"),
		PropertyModule.IsCustomizedStruct(FFluxPrimeDataConfig::StaticStruct(), NoInstanceLayouts));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSessionResolutionTest,
	"FluxPrime.Editor.Session.ExplicitResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSessionResolutionTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FluxPrimeEditorTest::ConfigureValidManager(Fixture);
	FFluxPrimeWorkbenchSession Session;
	FFluxPrimeWorkbenchSession OtherSession;
	TestNull(TEXT("Empty session never inherits a project profile"), Session.ResolveEffectiveDataStore());
	Session.PopulateFromManagerConfig(Fixture.Manager);
	TestNotNull(TEXT("Manager supplies its datastore"), Session.ResolveEffectiveDataStore());
	TestTrue(TEXT("Manager supplies its systems"), Session.ResolveEffectiveSystemsConfig() == Fixture.Systems);
	UFluxPrimeDataStoreConfiguration* Override = NewObject<UFluxPrimeDataStoreConfiguration>(Fixture.Package);
	Session.DataStoreOverride = Override;
	TestTrue(TEXT("Explicit datastore wins"), Session.ResolveEffectiveDataStore() == Override);
	TestNull(TEXT("Other session remains isolated"), OtherSession.ResolveEffectiveDataStore());
	Session.PopulateFromManagerConfig(nullptr);
	TestTrue(TEXT("Clearing manager preserves explicit override"), Session.ResolveEffectiveDataStore() == Override);
	Session.DataStoreOverride.Reset();
	TestNull(TEXT("Cleared session has no fallback"), Session.ResolveEffectiveDataStore());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSessionIntakeTest,
	"FluxPrime.Editor.Session.AssetIntake",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSessionIntakeTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FFluxPrimeWorkbenchSession Session;
	UFluxPrimeBaseEntityConfiguration* Identity = NewObject<UFluxPrimeSessionTestIdentity>(Fixture.Package);
	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
	FFluxPrimeArchetypeEntityCatalog Entry;
	Entry.EntityIdentity = Identity;
	Entry.TotalEntityOnPool = 3;
	Catalog->ArchetypeEntityCatalog.Add(Entry);
	Catalog->ArchetypeEntityCatalog.Add(Entry);
	TestTrue(TEXT("Catalog accepted"), Session.AddAsset(Catalog));
	TestTrue(TEXT("Catalog is the explicit registration target"), Session.TargetCatalog.Get() == Catalog);
	TestEqual(TEXT("Repeated identities import once"), Session.WorkspaceIdentities.Num(), 1);
	TestTrue(TEXT("Framework identity accepted"), Session.AddAsset(Identity));
	TestEqual(TEXT("Repeated drop remains deduplicated"), Session.WorkspaceIdentities.Num(), 1);
	TestTrue(TEXT("Dropped identity selected"), Session.ActiveSelectedIdentity.Get() == Identity);
	UFluxPrimeAnimationData* VAT = NewObject<UFluxPrimeAnimationData>(Fixture.Package);
	TestTrue(TEXT("Standalone VAT accepted"), Session.AddAsset(VAT));
	TestTrue(TEXT("VAT becomes the inspected object"), Session.ActiveInspectedObject.Get() == VAT);
	TestTrue(TEXT("VAT intake retains the selected identity"), Session.ActiveSelectedIdentity.Get() == Identity);
	TestEqual(TEXT("VAT does not become another identity"), Session.WorkspaceIdentities.Num(), 1);
	TestEqual(TEXT("Drop preserves catalog entries"), Catalog->ArchetypeEntityCatalog.Num(), 2);
	TestFalse(TEXT("Drop leaves package clean"), Fixture.Package->IsDirty());
	TestFalse(TEXT("Unsupported object rejected"), Session.AddAsset(Fixture.Package));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSessionLifetimeTest,
	"FluxPrime.Editor.Session.RetainsAssetsUntilSessionCloses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSessionLifetimeTest::RunTest(const FString& Parameters)
{
	TWeakObjectPtr<UFluxPrimeSessionTestIdentity> Identity;
	TWeakObjectPtr<UFluxPrimeAnimationData> VAT;
	{
		FFluxPrimeWorkbenchSession Session;
		Identity = NewObject<UFluxPrimeSessionTestIdentity>(GetTransientPackage());
		VAT = NewObject<UFluxPrimeAnimationData>(GetTransientPackage());
		Session.AddAsset(VAT.Get());
		Session.AddAsset(Identity.Get());
		CollectGarbage(RF_NoFlags);
		TestTrue(TEXT("Open session retains a dropped identity through GC"), Identity.IsValid());
		TestTrue(TEXT("Open session retains an inactive VAT through GC"), VAT.IsValid());
	}
	CollectGarbage(RF_NoFlags);
	TestFalse(TEXT("Closed session releases its identity"), Identity.IsValid());
	TestFalse(TEXT("Closed session releases its VAT"), VAT.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSessionDraftValidationTest,
	"FluxPrime.Editor.Session.ValidatesUnregisteredDraft",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSessionDraftValidationTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FFluxPrimeWorkbenchSession Session;
	UFluxPrimeEditorTestIdentity* Draft = NewObject<UFluxPrimeEditorTestIdentity>(Fixture.Package);
	Draft->Identity = NAME_None;
	Session.AddAsset(Draft);
	const auto Report = Session.Validate();
	TestTrue(TEXT("Unregistered draft receives identity diagnostics"), Report.Diagnostics.ContainsByPredicate(
		[Draft](const FFluxPrimeDiagnostic& Diagnostic) { return Diagnostic.IsError() && Diagnostic.Asset.Get() == Draft; }));
	TestNull(TEXT("Validation does not assign a target catalog"), Session.TargetCatalog.Get());
	TestFalse(TEXT("Validation does not dirty the draft package"), Fixture.Package->IsDirty());
	FFluxPrimeWorkbenchSession Other;
	TestFalse(TEXT("Other session does not inspect this draft"), Other.Validate().Diagnostics.ContainsByPredicate(
		[Draft](const FFluxPrimeDiagnostic& Diagnostic) { return Diagnostic.Asset.Get() == Draft; }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSessionGenericValidationTest,
	"FluxPrime.Editor.Session.GenericDomainValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSessionGenericValidationTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FFluxPrimeWorkbenchSession Session;
	auto* Identity = NewObject<UFluxPrimeSessionTestIdentity>(Fixture.Package);
	Session.AddAsset(Identity);
	const auto Report = Session.Validate();
	TestFalse(TEXT("Generic session does not demand a Crowds identity"), Report.Diagnostics.ContainsByPredicate(
		[](const FFluxPrimeDiagnostic& D) { return D.Code == TEXT("Catalog.IdentityClass"); }));
	TestTrue(TEXT("Generic identity still gets shared name validation"), Report.Diagnostics.ContainsByPredicate(
		[](const FFluxPrimeDiagnostic& D) { return D.Code == TEXT("Catalog.IdentityNameEmpty"); }));
	FluxPrimeEditorTest::ConfigureValidManager(Fixture);
	Session.PopulateFromManagerConfig(Fixture.Manager);
	TestTrue(TEXT("Explicit Crowds manager rejects incompatible identity"), Session.Validate().Diagnostics.ContainsByPredicate(
		[](const FFluxPrimeDiagnostic& D) { return D.Code == TEXT("Catalog.IdentityClass"); }));
	return true;
}

#include "DragAndDrop/AssetDragDropOp.h"
#include "Editor.h"
#include "Engine/World.h"
#include "IDetailsView.h"
#include "Layout/Children.h"
#include "ScopedTransaction.h"
#include "Settings/FluxPrimeWorkbenchUserSettings.h"
#include "Workbench/FluxPrimeWorkbenchWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeLinkedVATInspectorTest,
	"FluxPrime.Editor.Session.LinkedVATInspector",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeLinkedVATInspectorTest::RunTest(const FString& Parameters)
{
	if (!TestTrue(TEXT("Requires an idle editor"), GEditor && !GEditor->PlayWorld))
	{
		return false;
	}
	// Exercise the real drop handler without constructing a decorator window or thumbnail.
	struct FIdentityDrop : FAssetDragDropOp
	{
		explicit FIdentityDrop(UObject* Asset)
		{
			bCreateNewWindow = false;
			Init({FAssetData(Asset)}, {}, static_cast<UActorFactory*>(nullptr));
		}
		virtual void InitThumbnail() override {}
	};

	FluxPrimeEditorTest::FScopedEditorTestDomain Domain;
	UPackage* IdentityPackage = CreatePackage(*FString::Printf(TEXT("/Temp/FluxPrimeIdentity_%s"), *FGuid::NewGuid().ToString()));
	auto* Identity = NewObject<UFluxPrimeEditorTestIdentity>(IdentityPackage);
	UPackage* VATPackage = CreatePackage(*FString::Printf(TEXT("/Temp/FluxPrimeVAT_%s"), *FGuid::NewGuid().ToString()));
	auto* VAT = NewObject<UFluxPrimeAnimationData>(VATPackage, NAME_None, RF_Transactional);
	Identity->AnimationData = VAT;
	VAT->NumFrames = 20;
	VAT->Animations.SetNum(2);
	VAT->Animations[0].EndFrame = 9;
	VAT->Animations[1].StartFrame = 10;
	VAT->Animations[1].EndFrame = 19;
	VAT->DataAnimations.AddDefaulted_GetRef().Variants.SetNum(2);
	VAT->RefreshAnimationBounds();
	VATPackage->SetDirtyFlag(false);

	// Keep the two panels under test out of the initial dock, independent of local layout settings.
	TGuardValue<FString> Layout(GetMutableDefault<UFluxPrimeWorkbenchUserSettings>()->DockLayoutJson,
		TEXT("{\"Type\":\"LeafWell\",\"PanelIds\":[\"FluxPrimeWorkbench.Details\"]}"));
	const auto Workbench = SNew(FluxPrimeWorkbench::SWorkbench);
	const auto Inspector = Workbench->MakeInspectorPanel();
	const auto View = StaticCastSharedRef<IDetailsView>(Inspector->GetChildren()->GetChildAt(1));
	const auto DropZone = Workbench->MakeArchetypesPanel();
	const FDragDropEvent Drop{FPointerEvent(), MakeShared<FIdentityDrop>(Identity)};
	const FGeometry Geometry;
	DropZone->OnDragOver(Geometry, Drop);
	if (!TestTrue(TEXT("Workbench accepts a linked identity"), DropZone->OnDrop(Geometry, Drop).IsEventHandled()))
	{
		return false;
	}
	Workbench->Tick(Geometry, 1.0, 0.0f);
	TestTrue(TEXT("Inspector follows the soft link across packages"), View->GetSelectedObjects().Contains(VAT));
	FProperty* Variants = FFluxPrimeAnimationDefinition::StaticStruct()->FindPropertyByName(TEXT("Variants"));
	if (!TestNotNull(TEXT("The definition exposes its serialized variants"), Variants))
	{
		return false;
	}
	if (!Variants->HasAnyPropertyFlags(CPF_Edit))
	{
		// Observe the actual rows generated by PropertyEditor while the core editing gate is closed.
		const FIsPropertyVisible Visible = View->GetIsPropertyVisibleDelegate();
		const FIsPropertyReadOnly ReadOnly = View->GetIsPropertyReadOnlyDelegate();
		TSet<FName> Inspected;
		View->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateLambda(
			[&](const FPropertyAndParent& Row)
			{
				const bool bVisible = !Visible.IsBound() || Visible.Execute(Row);
				if (bVisible && Row.Property.GetOwnerStruct() == FFluxPrimeAnimationVariant::StaticStruct() &&
					ReadOnly.IsBound() && ReadOnly.Execute(Row))
				{
					Inspected.Add(Row.Property.GetFName());
				}
				return bVisible;
			}));
		View->ForceRefresh();
		View->SetIsPropertyVisibleDelegate(Visible);
		for (const FName Field : {FName(TEXT("AnimationIndex")), FName(TEXT("AnimationStartFrame")),
			FName(TEXT("AnimationEndFrame")), FName(TEXT("Weight")), FName(TEXT("Notifies"))})
		{
			TestTrue(FString::Printf(TEXT("%s is visible and read-only during rollout"), *Field.ToString()),
				Inspected.Contains(Field));
		}
	}
	TestFalse(TEXT("Inspection leaves the linked package clean"), VATPackage->IsDirty());
	TestTrue(TEXT("VAT editing is enabled outside PIE"), View->IsPropertyEditingEnabled());
	{
		TGuardValue<TObjectPtr<UWorld>> PlayWorld(GEditor->PlayWorld, GEditor->GetEditorWorldContext().World());
		TestFalse(TEXT("PIE disables the linked inspector"), View->IsPropertyEditingEnabled());
	}

	int32 Refreshes = 0;
	View->SetOnObjectArrayChanged(FOnObjectArrayChanged::CreateLambda(
		[&Refreshes, VAT](const FString&, const TArray<UObject*>& Objects)
		{
			if (Objects.Contains(VAT)) ++Refreshes;
		}));
	{
		const FScopedTransaction Transaction(FText::FromString(TEXT("Edit linked variant")));
		if (!TestTrue(TEXT("Linked edit enters the undo transaction"), VAT->Modify()))
		{
			View->SetOnObjectArrayChanged(FOnObjectArrayChanged());
			return false;
		}
		FEditPropertyChain Chain;
		Chain.AddTail(VAT->GetClass()->FindPropertyByName(TEXT("DataAnimations")));
		Chain.AddTail(Variants);
		FProperty* Index = FFluxPrimeAnimationVariant::StaticStruct()->FindPropertyByName(TEXT("AnimationIndex"));
		Chain.AddTail(Index);
		Chain.SetActiveMemberPropertyNode(Chain.GetHead()->GetValue());
		Chain.SetActivePropertyNode(Index);
		VAT->PreEditChange(Chain);
		VAT->DataAnimations[0].Variants[1].AnimationIndex = 1;
		FPropertyChangedEvent Event(Index, EPropertyChangeType::ValueSet);
		FPropertyChangedChainEvent Nested(Chain, Event);
		VAT->PostEditChangeChainProperty(Nested);
	}
	Workbench->Tick(Geometry, 2.0, 0.0f);
	TestTrue(TEXT("A nested linked edit rebuilds the same DetailsView"), Refreshes > 0);
	TestEqual(TEXT("The selected clip uses the new bake"), VAT->DataAnimations[0].Variants[1].AnimationEndFrame, 19);
	Refreshes = 0;
	TestTrue(TEXT("Nested edit is undoable"), GEditor->UndoTransaction());
	Workbench->Tick(Geometry, 3.0, 0.0f);
	TestTrue(TEXT("Undo refreshes the linked view"), Refreshes > 0);
	View->SetOnObjectArrayChanged(FOnObjectArrayChanged());
	TestEqual(TEXT("Undo restores the original clip"), VAT->DataAnimations[0].Variants[1].AnimationIndex, 0);
	TestEqual(TEXT("Undo restores its bounds"), VAT->DataAnimations[0].Variants[1].AnimationEndFrame, 9);
	Identity->AnimationData.Reset();
	Identity->PostEditChange();
	Workbench->Tick(Geometry, 4.0, 0.0f);
	TestTrue(TEXT("Clearing the link also clears the inspector"), View->GetSelectedObjects().IsEmpty());
	return true;
}
#endif
