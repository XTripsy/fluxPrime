#include "Authoring/FluxPrimeAuthoringMenus.h"
#include "Authoring/FluxPrimeAuthoringService.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "ToolMenus.h"
#include "Framework/Docking/TabManager.h"
#include "ContentBrowserMenuContexts.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Misc/MessageDialog.h"

namespace FluxPrimeAuthoringMenus
{
	static void ShowResult(const FFluxPrimeAuthoringResult& Result)
	{
		if (!Result.bSucceeded)
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Result.Error + TEXT("\n") + FString::Join(Result.RemainingPaths, TEXT("\n"))));
		}
		else if (!Result.CreatedAssets.IsEmpty())
		{
			FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get().SyncBrowserToAssets(Result.CreatedAssets);
		}
	}
	void OpenRegistrationDialog(UFluxPrimeBaseEntityConfiguration* Identity,
		TFunction<FFluxPrimeResolvedProfile()> ResolveContext, TFunction<void()> OnRegistered)
	{
		TWeakObjectPtr<UFluxPrimeBaseEntityConfiguration> WeakIdentity = Identity;
		auto Window = SNew(SWindow).Title(FText::FromString(TEXT("Register to Catalog"))).ClientSize(FVector2D(440, 150)).SupportsMaximize(false).SupportsMinimize(false);
		TSharedPtr<SEditableTextBox> Pool;
		TWeakPtr<SWindow> WeakWindow = Window;
		Window->SetContent(SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("Pool capacity (1–32767)")))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Pool, SEditableTextBox).Text(FText::FromString(TEXT("1")))]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("Validate and register"))).OnClicked_Lambda([WeakWindow, Pool, WeakIdentity, ResolveContext, OnRegistered]()
			{
				int32 Capacity = 0;
				LexTryParseString(Capacity, *Pool->GetText().ToString());
				const auto Result = FFluxPrimeAuthoringService::Register(ResolveContext(), WeakIdentity.Get(), Capacity);
				ShowResult(Result);
				if (Result.bSucceeded)
				{
					if (OnRegistered) OnRegistered();
					if (WeakWindow.IsValid()) WeakWindow.Pin()->RequestDestroyWindow();
				}
				return FReply::Handled();
			})]);
		FSlateApplication::Get().AddModalWindow(Window, nullptr);
	}
	void OpenDraftDialog(TFunction<void(UFluxPrimeBaseEntityConfiguration*)> OnCreated)
	{
		auto Window = SNew(SWindow).Title(FText::FromString(TEXT("Create Entity Draft"))).ClientSize(FVector2D(440, 230)).SupportsMaximize(false).SupportsMinimize(false);
		TSharedPtr<SEditableTextBox> Path, Name;
		TSharedPtr<SCheckBox> VAT;
		TWeakPtr<SWindow> WeakWindow = Window;
		Window->SetContent(SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("Project folder")))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Path, SEditableTextBox).Text(FText::FromString(GetDefault<UFluxPrimeEditorSettings>()->AssetRoot))]
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("Entity name")))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Name, SEditableTextBox)]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(VAT, SCheckBox)[SNew(STextBlock).Text(FText::FromString(TEXT("Create VAT asset")))]]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("Create draft"))).OnClicked_Lambda([WeakWindow, Path, Name, VAT, OnCreated]()
			{
				FFluxPrimeDraftRequest Request;
				Request.PackagePath = Path->GetText().ToString(); Request.Name = Name->GetText().ToString();
				Request.bCreateVAT = VAT->IsChecked();
				Request.IdentityTemplate = GetDefault<UFluxPrimeEditorSettings>()->IdentityTemplate;
				Request.StateTemplate = GetDefault<UFluxPrimeEditorSettings>()->StateTemplate;
				const auto Result = FFluxPrimeAuthoringService::CreateDraft(Request);
				ShowResult(Result);
				if (Result.bSucceeded)
				{
					if (OnCreated)
					{
						for (UObject* Asset : Result.CreatedAssets)
							if (auto* Identity = Cast<UFluxPrimeBaseEntityConfiguration>(Asset)) OnCreated(Identity);
					}
					if (WeakWindow.IsValid()) WeakWindow.Pin()->RequestDestroyWindow();
				}
				return FReply::Handled();
			})]);
		FSlateApplication::Get().AddModalWindow(Window, nullptr);
	}
	void Register()
	{
		FToolMenuOwnerScoped Owner(TEXT("FluxPrimeAuthoring"));
		UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Window"))->FindOrAddSection(TEXT("FluxPrime"))
			.AddMenuEntry(TEXT("FluxPrimeWorkbench"), FText::FromString(TEXT("FluxPrime Entity & Behavior Workbench")),
				FText::FromString(TEXT("Inspect and validate entity configurations.")), FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([] { FGlobalTabmanager::Get()->TryInvokeTab(FName(TEXT("FluxPrimeWorkbench"))); })));
		UToolMenu* Add = UToolMenus::Get()->ExtendMenu(TEXT("ContentBrowser.AddNewContextMenu"));
		Add->FindOrAddSection(TEXT("FluxPrime")).AddMenuEntry(TEXT("FluxPrimeDraft"), FText::FromString(TEXT("Create Entity Draft")),
			FText::FromString(TEXT("Create unregistered State, Identity and optional VAT assets.")), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([] { OpenDraftDialog({}); })));
		UToolMenu* Assets = UToolMenus::Get()->ExtendMenu(TEXT("ContentBrowser.AssetContextMenu"));
		Assets->AddDynamicSection(TEXT("FluxPrimeRegistration"), FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
		{
			const auto* Context = Menu->FindContext<UContentBrowserAssetContextMenuContext>();
			if (!Context || Context->SelectedAssets.Num() != 1) return;
			const FAssetData Asset = Context->SelectedAssets[0];
			UClass* Class = Asset.GetClass();
			if (!Class || !Class->IsChildOf(UFluxPrimeBaseEntityConfiguration::StaticClass())) return;
			for (const auto& Profile : GetDefault<UFluxPrimeEditorSettings>()->Profiles)
			{
				Menu->FindOrAddSection(TEXT("FluxPrime")).AddMenuEntry(Profile.ProfileName,
					FText::FromString(TEXT("Register to Catalog: ") + Profile.ProfileName.ToString()),
					FText::FromString(TEXT("Choose pool capacity, validate, then register.")), FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([Asset, Profile]()
					{
						OpenRegistrationDialog(Cast<UFluxPrimeBaseEntityConfiguration>(Asset.GetAsset()),
							[Profile] { return FFluxPrimeConfigurationResolver::ResolveProfile(Profile); }, {});
					})));
			}
		}));
	}
	void Unregister() { UToolMenus::UnregisterOwner(TEXT("FluxPrimeAuthoring")); }
}
