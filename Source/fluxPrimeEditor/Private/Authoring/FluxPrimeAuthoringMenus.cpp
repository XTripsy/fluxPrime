#include "Authoring/FluxPrimeAuthoringMenus.h"
#include "Authoring/FluxPrimeAuthoringService.h"
#include "Authoring/FluxPrimeVATBakeService.h"
#include "Authoring/FluxPrimeVATLODService.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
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
			FString Message = Result.Error;
			if (!Result.RemainingPaths.IsEmpty())
			{
				Message += TEXT("\n") + FString::Join(Result.RemainingPaths, TEXT("\n"));
			}
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Message));
			return;
		}

		if (!Result.CreatedAssets.IsEmpty())
		{
			FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get().SyncBrowserToAssets(Result.CreatedAssets);
		}
		if (!Result.Warnings.IsEmpty())
		{
			FMessageDialog::Open(
				EAppMsgType::Ok,
				FText::FromString(TEXT("Completed with warnings:\n - ") + FString::Join(Result.Warnings, TEXT("\n - "))));
		}
	}

	static void ShowBakeResult(const FFluxPrimeVATBakeResult& Result)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Result.ToSummary()));
	}

	static void ShowLODBakeResult(const FFluxPrimeVATLODResult& Result)
	{
		if (Result.bSucceeded && !Result.CreatedAssets.IsEmpty())
		{
			FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get().SyncBrowserToAssets(Result.CreatedAssets);
		}
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Result.ToSummary()));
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
		const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>();
		Window->SetContent(SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("Project folder")))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Path, SEditableTextBox).Text(FText::FromString(Settings ? Settings->AssetRoot : TEXT("/Game/Systems/fluxPrime")))]
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("Entity name")))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Name, SEditableTextBox)]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(VAT, SCheckBox)[SNew(STextBlock).Text(FText::FromString(TEXT("Create VAT bundle (DA + 3 Textures + MI)")))]]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("Create draft"))).OnClicked_Lambda([WeakWindow, Path, Name, VAT, OnCreated]()
			{
				const UFluxPrimeEditorSettings* CurrentSettings = GetDefault<UFluxPrimeEditorSettings>();
				FFluxPrimeDraftRequest Request;
				Request.PackagePath = Path->GetText().ToString();
				Request.Name = Name->GetText().ToString();
				Request.bCreateVAT = VAT->IsChecked();
				Request.bUseVATSubfolder = CurrentSettings ? CurrentSettings->bDefaultVATUseSubfolder : true;
				if (CurrentSettings)
				{
					Request.IdentityTemplate = CurrentSettings->IdentityTemplate;
					Request.StateTemplate = CurrentSettings->StateTemplate;
				}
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

	void OpenVATBundleDialog(TFunction<void(UFluxPrimeAnimationData*)> OnCreated)
	{
		auto Window = SNew(SWindow).Title(FText::FromString(TEXT("Create VAT Bundle"))).ClientSize(FVector2D(440, 230)).SupportsMaximize(false).SupportsMinimize(false);
		TSharedPtr<SEditableTextBox> Path, Name;
		TSharedPtr<SCheckBox> UseSubfolder;
		TWeakPtr<SWindow> WeakWindow = Window;
		const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>();
		const bool bDefaultSubfolder = Settings ? Settings->bDefaultVATUseSubfolder : true;
		Window->SetContent(SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("Project folder")))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Path, SEditableTextBox).Text(FText::FromString(Settings ? Settings->AssetRoot : TEXT("/Game/Systems/fluxPrime")))]
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("Asset name")))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Name, SEditableTextBox)]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(UseSubfolder, SCheckBox)
				.IsChecked(bDefaultSubfolder ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
				[SNew(STextBlock).Text(FText::FromString(TEXT("Place textures and MI in VAT/ subfolder")))]]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("Create VAT bundle"))).OnClicked_Lambda([WeakWindow, Path, Name, UseSubfolder, OnCreated]()
			{
				FFluxPrimeVATBundleRequest Request;
				Request.PackagePath = Path->GetText().ToString();
				Request.Name = Name->GetText().ToString();
				Request.bUseVATSubfolder = UseSubfolder->IsChecked();
				const auto Result = FFluxPrimeAuthoringService::CreateVATBundle(Request);
				ShowResult(Result);
				if (Result.bSucceeded)
				{
					if (OnCreated)
					{
						for (UObject* Asset : Result.CreatedAssets)
						{
							if (auto* AnimationData = Cast<UFluxPrimeAnimationData>(Asset))
							{
								OnCreated(AnimationData);
								break;
							}
						}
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
		FToolMenuSection& AddSection = Add->FindOrAddSection(TEXT("FluxPrime"));
		AddSection.AddMenuEntry(TEXT("FluxPrimeDraft"), FText::FromString(TEXT("Create Entity Draft")),
			FText::FromString(TEXT("Create unregistered State, Identity and optional VAT bundle assets.")), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([] { OpenDraftDialog({}); })));
		AddSection.AddMenuEntry(TEXT("FluxPrimeVATBundle"), FText::FromString(TEXT("Create VAT Bundle")),
			FText::FromString(TEXT("Create Animation DataAsset, shared BonePosition/BoneRotation textures in VAT/, and LOD0 BoneWeight + Material Instance in VAT/LOD0/.")), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([] { OpenVATBundleDialog({}); })));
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
		Assets->AddDynamicSection(TEXT("FluxPrimeVATActions"), FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
		{
			const auto* Context = Menu->FindContext<UContentBrowserAssetContextMenuContext>();
			if (!Context || Context->SelectedAssets.Num() != 1) return;
			const FAssetData Asset = Context->SelectedAssets[0];
			UClass* Class = Asset.GetClass();
			if (!Class || !Class->IsChildOf(UFluxPrimeAnimationData::StaticClass())) return;
			FToolMenuSection& VATSection = Menu->FindOrAddSection(TEXT("FluxPrime"));
			VATSection.AddMenuEntry(TEXT("FluxPrimeBakeVAT"),
				FText::FromString(TEXT("Bake VAT")),
				FText::FromString(TEXT("Configure lightmap UVs, bake VAT textures, sync clip frame ranges, and update target Material Instances.")),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([Asset]()
				{
					UFluxPrimeAnimationData* AnimationData = Cast<UFluxPrimeAnimationData>(Asset.GetAsset());
					const FFluxPrimeVATBakeResult BakeResult = FFluxPrimeVATBakeService::BakeVAT(
						AnimationData,
						FFluxPrimeVATBakeOptions::FromSettings());
					ShowBakeResult(BakeResult);
				})));
			VATSection.AddMenuEntry(TEXT("FluxPrimeBuildAndBakeVATLODs"),
				FText::FromString(TEXT("Build & Bake VAT LODs")),
				FText::FromString(TEXT("Build StaticMesh LODs, provision VAT/LOD<n>/ assets, wire per-LOD Material Slots, and bake Bone-mode VAT per LOD (falls back to single-LOD Bake VAT when LODSettings is empty). Note: the current automation version only supports 1 material per model.")),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([Asset]()
				{
					UFluxPrimeAnimationData* AnimationData = Cast<UFluxPrimeAnimationData>(Asset.GetAsset());
					const FFluxPrimeVATLODResult LODResult = FFluxPrimeVATLODService::BuildAndBakeLODs(
						AnimationData,
						FFluxPrimeVATBakeOptions::FromSettings());
					ShowLODBakeResult(LODResult);
				})));
		}));
	}
	void Unregister() { UToolMenus::UnregisterOwner(TEXT("FluxPrimeAuthoring")); }
}
