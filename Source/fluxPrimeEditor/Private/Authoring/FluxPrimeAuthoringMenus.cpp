#include "Authoring/FluxPrimeAuthoringMenus.h"
#include "Authoring/FluxPrimeAuthoringService.h"
#include "Authoring/FluxPrimeVATBakeService.h"
#include "Authoring/FluxPrimeVATLODService.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "PropertyCustomizationHelpers.h"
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
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Misc/App.h"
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

	bool RunBuildAndBakeVATLODsWithPrompt(UFluxPrimeAnimationData* AnimationData, FFluxPrimeVATLODResult& OutResult)
	{
		FFluxPrimeVATBakeOptions Options = FFluxPrimeVATBakeOptions::FromSettings();

		if (AnimationData && AnimationData->LODSettings.IsEmpty())
		{
			const FFluxPrimeVATLODMeshInspection Inspection = FFluxPrimeVATLODService::InspectMeshLODCounts(AnimationData);
			if (Inspection.bHasMultiLODSource && FApp::CanEverRender() && !IsRunningCommandlet() && !FApp::IsUnattended())
			{
				enum class EEmptyLODChoice : uint8
				{
					Cancel,
					AutoFillAndBakeAll,
					BakeLOD0Only
				};

				EEmptyLODChoice Choice = EEmptyLODChoice::Cancel;
				FString BodyText = FString::Printf(
					TEXT("LODSettings is currently empty on '%s', but mesh LODs were detected:\n"
						" - StaticMesh LODs: %d\n"
						" - SkeletalMesh LODs: %d\n\n"
						"How would you like to proceed?"),
					*AnimationData->GetName(),
					Inspection.StaticMeshLODCount,
					Inspection.SkeletalMeshLODCount);

				if (Inspection.bStaticSingleWhileSkeletalMulti)
				{
					BodyText += FString::Printf(
						TEXT("\n\nWarning: StaticMesh currently has only %d LOD while SkeletalMesh has %d LODs. "
							"Auto-filling populates LODSettings from SkeletalMesh with PercentTriangles = 1.0; "
							"adjust PercentTriangles < 1.0 on LOD 1..N or mirror SkeletalMesh LODs via Create Entity Draft."),
						Inspection.StaticMeshLODCount,
						Inspection.SkeletalMeshLODCount);
				}

				TSharedRef<SWindow> PromptWindow = SNew(SWindow)
					.Title(FText::FromString(TEXT("LODSettings Empty — Multi-LOD Mesh Detected")))
					.ClientSize(FVector2D(520.0f, Inspection.bStaticSingleWhileSkeletalMulti ? 230.0f : 180.0f))
					.SupportsMaximize(false)
					.SupportsMinimize(false);
				TWeakPtr<SWindow> WeakPrompt = PromptWindow;

				PromptWindow->SetContent(
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					.Padding(12.0f)
					[
						SNew(STextBlock)
						.AutoWrapText(true)
						.Text(FText::FromString(BodyText))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(12.0f, 0.0f, 12.0f, 12.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(0.0f, 0.0f, 8.0f, 0.0f)
						[
							SNew(SButton)
							.Text(FText::FromString(TEXT("Auto-fill from Mesh LODs & Bake All")))
							.OnClicked_Lambda([&Choice, WeakPrompt]()
							{
								Choice = EEmptyLODChoice::AutoFillAndBakeAll;
								if (const TSharedPtr<SWindow> Pin = WeakPrompt.Pin())
								{
									Pin->RequestDestroyWindow();
								}
								return FReply::Handled();
							})
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(0.0f, 0.0f, 8.0f, 0.0f)
						[
							SNew(SButton)
							.Text(FText::FromString(TEXT("Bake LOD0 Only")))
							.OnClicked_Lambda([&Choice, WeakPrompt]()
							{
								Choice = EEmptyLODChoice::BakeLOD0Only;
								if (const TSharedPtr<SWindow> Pin = WeakPrompt.Pin())
								{
									Pin->RequestDestroyWindow();
								}
								return FReply::Handled();
							})
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SButton)
							.Text(FText::FromString(TEXT("Cancel")))
							.OnClicked_Lambda([&Choice, WeakPrompt]()
							{
								Choice = EEmptyLODChoice::Cancel;
								if (const TSharedPtr<SWindow> Pin = WeakPrompt.Pin())
								{
									Pin->RequestDestroyWindow();
								}
								return FReply::Handled();
							})
						]
					]);

				FSlateApplication::Get().AddModalWindow(PromptWindow, nullptr);

				if (Choice == EEmptyLODChoice::Cancel)
				{
					return false;
				}
				if (Choice == EEmptyLODChoice::BakeLOD0Only)
				{
					const FFluxPrimeVATBakeResult SingleResult = FFluxPrimeVATBakeService::BakeVAT(AnimationData, Options);
					OutResult = FFluxPrimeVATLODResult();
					OutResult.bSucceeded = SingleResult.bSucceeded;
					OutResult.bUsedSingleLODFallback = true;
					OutResult.UpdatedMaterialCount = SingleResult.UpdatedMaterialCount;
					OutResult.Errors = SingleResult.Errors;
					OutResult.Warnings = SingleResult.Warnings;
					OutResult.DirtyAssets = SingleResult.DirtyAssets;
					if (OutResult.bSucceeded)
					{
						OutResult.BuiltLODCount = 1;
						OutResult.BakedVATLODCount = 1;
					}
					return true;
				}

				Options.bAutoPopulateLODSettingsFromMesh = true;
			}
		}

		OutResult = FFluxPrimeVATLODService::BuildAndBakeLODs(AnimationData, Options);
		return true;
	}

	void OpenRegistrationDialog(UFluxPrimeBaseEntityConfiguration* Identity,
		TFunction<FFluxPrimeResolvedProfile()> ResolveContext, TFunction<void()> OnRegistered)
	{
		if (!FApp::CanEverRender() || IsRunningCommandlet() || FApp::IsUnattended())
		{
			return;
		}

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
		if (!FApp::CanEverRender() || IsRunningCommandlet() || FApp::IsUnattended())
		{
			return;
		}

		struct FDraftDialogState
		{
			FString SkeletalMeshPath;
			FString StaticMeshPath;
			FString StaticLODBaseMaterialPath;
			FString DefaultAlbedoTexturePath;
			TArray<FString> AnimSequencePaths;
			TWeakPtr<SCheckBox> VATCheck;
			TWeakPtr<SCheckBox> LastLODNoWPOCheck;
			TWeakPtr<SVerticalBox> AnimListBox;
		};

		TSharedRef<FDraftDialogState> State = MakeShared<FDraftDialogState>();
		auto Window = SNew(SWindow)
			.Title(FText::FromString(TEXT("Create Entity Draft")))
			.ClientSize(FVector2D(560.0f, 640.0f))
			.SupportsMaximize(false)
			.SupportsMinimize(false);

		TSharedPtr<SEditableTextBox> Path, Name;
		TSharedPtr<SCheckBox> VAT, MirrorLODs, LastLODNoWPO, AutoBakeVAT;
		TSharedPtr<SVerticalBox> AnimListBox;
		TWeakPtr<SWindow> WeakWindow = Window;
		const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>();

		TSharedRef<TFunction<void()>> RebuildAnimList = MakeShared<TFunction<void()>>();
		TWeakPtr<TFunction<void()>> WeakRebuildAnimList = RebuildAnimList;
		*RebuildAnimList = [State, WeakRebuildAnimList]()
		{
			const TSharedPtr<SVerticalBox> ListBox = State->AnimListBox.Pin();
			if (!ListBox.IsValid())
			{
				return;
			}
			ListBox->ClearChildren();
			for (int32 Index = 0; Index < State->AnimSequencePaths.Num(); ++Index)
			{
				ListBox->AddSlot()
				.AutoHeight()
				.Padding(0.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(SObjectPropertyEntryBox)
						.AllowedClass(UAnimSequence::StaticClass())
						.AllowClear(true)
						.DisplayUseSelected(true)
						.DisplayBrowse(true)
						.DisplayThumbnail(false)
						.ObjectPath_Lambda([State, Index]() -> FString
						{
							return State->AnimSequencePaths.IsValidIndex(Index) ? State->AnimSequencePaths[Index] : FString();
						})
						.OnObjectChanged_Lambda([State, Index](const FAssetData& AssetData)
						{
							if (State->AnimSequencePaths.IsValidIndex(Index))
							{
								State->AnimSequencePaths[Index] = AssetData.GetObjectPathString();
							}
						})
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SButton)
						.Text(FText::FromString(TEXT("Remove")))
						.OnClicked_Lambda([State, Index, WeakRebuildAnimList]()
						{
							if (State->AnimSequencePaths.IsValidIndex(Index))
							{
								State->AnimSequencePaths.RemoveAt(Index);
								if (const TSharedPtr<TFunction<void()>> PinRebuild = WeakRebuildAnimList.Pin())
								{
									(*PinRebuild)();
								}
							}
							return FReply::Handled();
						})
					]
				];
			}
		};

		Window->SetContent(
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			.Padding(12.0f)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Project folder")))
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SAssignNew(Path, SEditableTextBox)
					.Text(FText::FromString(Settings ? Settings->AssetRoot : TEXT("/Game/Systems/fluxPrime")))
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Entity name")))
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SAssignNew(Name, SEditableTextBox)
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SAssignNew(VAT, SCheckBox)
					[
						SNew(STextBlock).Text(FText::FromString(TEXT("Create VAT bundle (DA + shared VAT/ textures + VAT/LOD0..N/ assets)")))
					]
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Text(FText::FromString(TEXT("Note: Multi-LOD SkeletalMesh mirroring and VAT automation currently only supports 1 material per model.")))
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("SkeletalMesh (optional — auto-generates SM_<Name> when StaticMesh override is empty)")))
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(SObjectPropertyEntryBox)
					.AllowedClass(USkeletalMesh::StaticClass())
					.AllowClear(true)
					.DisplayUseSelected(true)
					.DisplayBrowse(true)
					.DisplayThumbnail(true)
					.ObjectPath_Lambda([State]() { return State->SkeletalMeshPath; })
					.OnObjectChanged_Lambda([State](const FAssetData& AssetData)
					{
						State->SkeletalMeshPath = AssetData.GetObjectPathString();
						if (!State->SkeletalMeshPath.IsEmpty())
						{
							if (const TSharedPtr<SCheckBox> VATPin = State->VATCheck.Pin())
							{
								if (!VATPin->IsChecked())
								{
									VATPin->SetIsChecked(ECheckBoxState::Checked);
								}
							}
						}
					})
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("StaticMesh override (optional — synced to both DA_<Name>_VAT and DA_<Name>_Identity)")))
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(SObjectPropertyEntryBox)
					.AllowedClass(UStaticMesh::StaticClass())
					.AllowClear(true)
					.DisplayUseSelected(true)
					.DisplayBrowse(true)
					.DisplayThumbnail(true)
					.ObjectPath_Lambda([State]() { return State->StaticMeshPath; })
					.OnObjectChanged_Lambda([State](const FAssetData& AssetData)
					{
						State->StaticMeshPath = AssetData.GetObjectPathString();
					})
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SAssignNew(MirrorLODs, SCheckBox)
					.IsChecked(ECheckBoxState::Checked)
					.IsEnabled_Lambda([State]()
					{
						const TSharedPtr<SCheckBox> VATPin = State->VATCheck.Pin();
						return VATPin.IsValid() && VATPin->IsChecked() && !State->SkeletalMeshPath.IsEmpty() && State->StaticMeshPath.IsEmpty();
					})
					.ToolTipText(FText::FromString(TEXT("Mirror all SkeletalMesh LODs and ScreenSizes into SM_<Name> and populate DA_<Name>_VAT->LODSettings. Only supports 1 material per model.")))
					[
						SNew(STextBlock).Text(FText::FromString(TEXT("Mirror all SkeletalMesh LODs into SM_<Name>")))
					]
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Default Albedo Texture (optional — applied to LOD0 MI and propagated to LOD1..N / _NoWPO)")))
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(SObjectPropertyEntryBox)
					.AllowedClass(UTexture2D::StaticClass())
					.AllowClear(true)
					.DisplayUseSelected(true)
					.DisplayBrowse(true)
					.DisplayThumbnail(true)
					.IsEnabled_Lambda([State]()
					{
						const TSharedPtr<SCheckBox> VATPin = State->VATCheck.Pin();
						return VATPin.IsValid() && VATPin->IsChecked();
					})
					.ObjectPath_Lambda([State]() { return State->DefaultAlbedoTexturePath; })
					.OnObjectChanged_Lambda([State](const FAssetData& AssetData)
					{
						State->DefaultAlbedoTexturePath = AssetData.GetObjectPathString();
					})
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					SAssignNew(LastLODNoWPO, SCheckBox)
					.IsEnabled_Lambda([State]()
					{
						const TSharedPtr<SCheckBox> VATPin = State->VATCheck.Pin();
						return VATPin.IsValid() && VATPin->IsChecked();
					})
					[
						SNew(STextBlock).Text(FText::FromString(TEXT("Disable WPO on farthest LOD (MI_*_VAT_LOD<last>_NoWPO, no BoneWeight)")))
					]
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Static LOD Base Material override (optional — falls back to Project Settings DefaultStaticLODBaseMaterial)")))
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(SObjectPropertyEntryBox)
					.AllowedClass(UMaterialInterface::StaticClass())
					.AllowClear(true)
					.DisplayUseSelected(true)
					.DisplayBrowse(true)
					.DisplayThumbnail(true)
					.IsEnabled_Lambda([State]()
					{
						const TSharedPtr<SCheckBox> VATPin = State->VATCheck.Pin();
						const TSharedPtr<SCheckBox> NoWPOPin = State->LastLODNoWPOCheck.Pin();
						return VATPin.IsValid() && VATPin->IsChecked() && NoWPOPin.IsValid() && NoWPOPin->IsChecked();
					})
					.ObjectPath_Lambda([State]() { return State->StaticLODBaseMaterialPath; })
					.OnObjectChanged_Lambda([State](const FAssetData& AssetData)
					{
						State->StaticLODBaseMaterialPath = AssetData.GetObjectPathString();
					})
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 4.0f, 0.0f, 4.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock).Text(FText::FromString(TEXT("AnimSequences (optional — added to DA_<Name>_VAT)")))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SButton)
						.Text(FText::FromString(TEXT("+ Add AnimSequence")))
						.IsEnabled_Lambda([State]()
						{
							const TSharedPtr<SCheckBox> VATPin = State->VATCheck.Pin();
							return VATPin.IsValid() && VATPin->IsChecked();
						})
						.OnClicked_Lambda([State, RebuildAnimList]()
						{
							State->AnimSequencePaths.AddDefaulted();
							(*RebuildAnimList)();
							return FReply::Handled();
						})
					]
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SAssignNew(AnimListBox, SVerticalBox)
					.IsEnabled_Lambda([State]()
					{
						const TSharedPtr<SCheckBox> VATPin = State->VATCheck.Pin();
						return VATPin.IsValid() && VATPin->IsChecked();
					})
				]
				+ SScrollBox::Slot()
				.Padding(0.0f, 4.0f, 0.0f, 8.0f)
				[
					SAssignNew(AutoBakeVAT, SCheckBox)
					.IsEnabled_Lambda([State]()
					{
						const TSharedPtr<SCheckBox> VATPin = State->VATCheck.Pin();
						if (!VATPin.IsValid() || !VATPin->IsChecked())
						{
							return false;
						}
						return State->AnimSequencePaths.ContainsByPredicate([](const FString& SeqPath)
						{
							return !SeqPath.IsEmpty();
						});
					})
					[
						SNew(STextBlock).Text(FText::FromString(TEXT("Auto-bake VAT LODs immediately after creating draft (requires >= 1 AnimSequence)")))
					]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(12.0f, 0.0f, 12.0f, 12.0f)
			[
				SNew(SButton)
				.Text(FText::FromString(TEXT("Create draft")))
				.OnClicked_Lambda([WeakWindow, Path, Name, VAT, MirrorLODs, LastLODNoWPO, AutoBakeVAT, State, OnCreated]()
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
					if (!State->SkeletalMeshPath.IsEmpty())
					{
						Request.SkeletalMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(State->SkeletalMeshPath));
					}
					if (!State->StaticMeshPath.IsEmpty())
					{
						Request.StaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(State->StaticMeshPath));
					}
					Request.bMirrorSkeletalMeshLODs = MirrorLODs.IsValid() ? MirrorLODs->IsChecked() : true;
					Request.bLastLODDisableWPO = LastLODNoWPO.IsValid() ? LastLODNoWPO->IsChecked() : false;
					if (!State->StaticLODBaseMaterialPath.IsEmpty())
					{
						Request.StaticLODBaseMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(State->StaticLODBaseMaterialPath));
					}
					if (!State->DefaultAlbedoTexturePath.IsEmpty())
					{
						Request.DefaultAlbedoTexture = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(State->DefaultAlbedoTexturePath));
					}
					for (const FString& SeqPath : State->AnimSequencePaths)
					{
						if (!SeqPath.IsEmpty())
						{
							Request.AnimSequences.Add(TSoftObjectPtr<UAnimSequence>(FSoftObjectPath(SeqPath)));
						}
					}
					Request.bAutoBakeVAT = AutoBakeVAT.IsValid() ? AutoBakeVAT->IsChecked() : false;

					const auto Result = FFluxPrimeAuthoringService::CreateDraft(Request);
					ShowResult(Result);
					if (Result.bSucceeded)
					{
						if (OnCreated)
						{
							for (UObject* Asset : Result.CreatedAssets)
							{
								if (auto* Identity = Cast<UFluxPrimeBaseEntityConfiguration>(Asset))
								{
									OnCreated(Identity);
								}
							}
						}
						if (WeakWindow.IsValid())
						{
							WeakWindow.Pin()->RequestDestroyWindow();
						}
					}
					return FReply::Handled();
				})
			]);

		State->VATCheck = VAT;
		State->LastLODNoWPOCheck = LastLODNoWPO;
		State->AnimListBox = AnimListBox;

		FSlateApplication::Get().AddModalWindow(Window, nullptr);
	}

	void OpenVATBundleDialog(TFunction<void(UFluxPrimeAnimationData*)> OnCreated)
	{
		if (!FApp::CanEverRender() || IsRunningCommandlet() || FApp::IsUnattended())
		{
			return;
		}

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

		// Create Entity Draft and Create VAT Bundle live inside the AssetTools-generated
		// "fluxPrime -> Workflows" AddNew submenu via UFluxPrimeCreateEntityDraftFactory and
		// UFluxPrimeCreateVATBundleFactory (UE 5.6 FNewAssetContextMenu registers category
		// submenus with NAME_None, so no UToolMenus extension hook exists for that submenu).

		UToolMenu* Assets = UToolMenus::Get()->ExtendMenu(TEXT("ContentBrowser.AssetContextMenu"));
		FToolMenuSection& FluxPrimeSection = Assets->FindOrAddSection(
			TEXT("FluxPrime"),
			TAttribute<FText>(),
			FToolMenuInsert(TEXT("GetAssetActions"), EToolMenuInsertType::After));
		FluxPrimeSection.AddDynamicEntry(TEXT("FluxPrimeAssetSubMenu"), FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& InSection)
		{
			const UContentBrowserAssetContextMenuContext* Context = InSection.FindContext<UContentBrowserAssetContextMenuContext>();
			if (!Context || Context->SelectedAssets.Num() != 1)
			{
				return;
			}

			const FAssetData Asset = Context->SelectedAssets[0];
			const UClass* AssetClass = Asset.GetClass(EResolveClass::No);
			if (!AssetClass)
			{
				return;
			}

			const bool bIsAnimationData = AssetClass->IsChildOf(UFluxPrimeAnimationData::StaticClass());
			const bool bIsEntityConfig = AssetClass->IsChildOf(UFluxPrimeBaseEntityConfiguration::StaticClass());
			const UFluxPrimeEditorSettings* Settings = bIsEntityConfig ? GetDefault<UFluxPrimeEditorSettings>() : nullptr;
			const bool bHasRegistrationProfiles = Settings && !Settings->Profiles.IsEmpty();

			if (!bIsAnimationData && !bHasRegistrationProfiles)
			{
				return;
			}

			InSection.AddSubMenu(
				TEXT("FluxPrimeSubMenu"),
				FText::FromString(TEXT("fluxPrime")),
				FText::FromString(TEXT("fluxPrime authoring and VAT actions.")),
				FNewToolMenuDelegate::CreateLambda([Asset, bIsAnimationData, bHasRegistrationProfiles](UToolMenu* SubMenu)
				{
					FToolMenuSection& SubSection = SubMenu->FindOrAddSection(TEXT("FluxPrimeActions"));
					if (bIsAnimationData)
					{
						SubSection.AddMenuEntry(
							TEXT("FluxPrimeBakeVAT"),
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
						SubSection.AddMenuEntry(
							TEXT("FluxPrimeBuildAndBakeVATLODs"),
							FText::FromString(TEXT("Build & Bake VAT LODs")),
							FText::FromString(TEXT("Build StaticMesh LODs, provision VAT/LOD<n>/ assets, wire per-LOD Material Slots, and bake Bone-mode VAT per LOD (falls back to single-LOD Bake VAT when LODSettings is empty). Note: the current automation version only supports 1 material per model.")),
							FSlateIcon(),
							FUIAction(FExecuteAction::CreateLambda([Asset]()
							{
								UFluxPrimeAnimationData* AnimationData = Cast<UFluxPrimeAnimationData>(Asset.GetAsset());
								FFluxPrimeVATLODResult LODResult;
								if (RunBuildAndBakeVATLODsWithPrompt(AnimationData, LODResult))
								{
									ShowLODBakeResult(LODResult);
								}
							})));
					}

					if (bHasRegistrationProfiles)
					{
						if (const UFluxPrimeEditorSettings* CurrentSettings = GetDefault<UFluxPrimeEditorSettings>())
						{
							for (const FFluxPrimeAuthoringProfile& Profile : CurrentSettings->Profiles)
							{
								SubSection.AddMenuEntry(
									Profile.ProfileName,
									FText::FromString(TEXT("Register to Catalog: ") + Profile.ProfileName.ToString()),
									FText::FromString(TEXT("Choose pool capacity, validate, then register.")),
									FSlateIcon(),
									FUIAction(FExecuteAction::CreateLambda([Asset, Profile]()
									{
										OpenRegistrationDialog(
											Cast<UFluxPrimeBaseEntityConfiguration>(Asset.GetAsset()),
											[Profile] { return FFluxPrimeConfigurationResolver::ResolveProfile(Profile); },
											{});
									})));
							}
						}
					}
				}));
		}));
	}
	void Unregister() { UToolMenus::UnregisterOwner(TEXT("FluxPrimeAuthoring")); }
}
