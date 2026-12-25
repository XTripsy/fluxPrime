#include "Workbench/FluxPrimeWorkbenchWidget.h"
#include "Authoring/FluxPrimeAuthoringMenus.h"
#include "Authoring/FluxPrimeVATBakeService.h"
#include "Authoring/FluxPrimeVATLODService.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "Details/FluxPrimeDataConfigCustomization.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "Editor.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "IDetailsView.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/MessageDialog.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyEditorModule.h"
#include "SDropTarget.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Settings/FluxPrimeWorkbenchUserSettings.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Workbench/FluxPrimeStateGraphPanel.h"
#include "Workbench/FluxPrimeWorkbenchPanels.h"
#include "Workbench/FluxPrimeWorkbenchSession.h"

namespace FluxPrimeWorkbench
{
	void SWorkbench::Construct(const FArguments& Args)
	{
		Session = MakeShared<FFluxPrimeWorkbenchSession>();
		TWeakPtr<FFluxPrimeWorkbenchSession> WeakSession = Session;

		FDetailsViewArgs DetailsArgs;
		DetailsArgs.bAllowSearch = true;
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		AssetDetails = PropertyEditor.CreateDetailView(DetailsArgs);
		Details = PropertyEditor.CreateDetailView(DetailsArgs);
		VATDetails = PropertyEditor.CreateDetailView(DetailsArgs);

		for (const auto& View : { AssetDetails, Details, VATDetails })
		{
			View->RegisterInstancedCustomPropertyTypeLayout(
				FFluxPrimeDataConfig::StaticStruct()->GetFName(),
				FOnGetPropertyTypeCustomizationInstance::CreateLambda([WeakSession]
				{
					return FFluxPrimeDataConfigCustomization::MakeInstance(WeakSession);
				}));
			View->SetIsPropertyEditingEnabledDelegate(FIsPropertyEditingEnabled::CreateLambda([] { return !IsPIE(); }));
		}
		Session->OnSessionChanged.AddSP(this, &SWorkbench::RefreshSessionDetails);

		OwnerTab = Args._OwnerTab;
		RootDockNode = LoadOrCreateDefaultLayout();

		TWeakPtr<SWorkbench> WeakSelf = SharedThis(this);

		ChildSlot
		[
			SNew(SVerticalBox)
			// Toolbar
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(FText::FromString(TEXT("Refresh validation")))
					.OnClicked_Lambda([this] { Refresh(); return FReply::Handled(); })
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(FText::FromString(TEXT("Preview auto-sort")))
					.IsEnabled_Lambda([] { return !IsPIE(); })
					.OnClicked_Lambda([this] { PreviewSystems(); return FReply::Handled(); })
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(FText::FromString(TEXT("Apply auto-sort")))
					.IsEnabled_Lambda([this] { return !IsPIE() && SystemPreview.bSucceeded; })
					.OnClicked_Lambda([this] { ApplySystems(); return FReply::Handled(); })
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SComboButton)
					.ButtonContent()
					[
						SNew(STextBlock).Text(FText::FromString(TEXT("Panels")))
					]
					.OnGetMenuContent(this, &SWorkbench::MakePanelsMenu)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text_Lambda([]
					{
						return FText::FromString(IsLayoutLocked() ? TEXT("Layout Locked") : TEXT("Layout Unlocked"));
					})
					.ToolTipText(FText::FromString(TEXT("Locked keeps the dock structure frozen and hides panel close buttons. Splitters stay live.")))
					.OnClicked_Lambda([this] { ToggleLayoutLock(); return FReply::Handled(); })
				]
			]
			// Status bar
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SAssignNew(Status, STextBlock).AutoWrapText(true)
			]
			// Embedded Dock Space
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SAssignNew(DockSpace, SFluxPrimeDockSpace)
				.RootNode(RootDockNode)
				.OnCloseTab_Lambda([WeakSelf](FName PanelId)
				{
					if (TSharedPtr<SWorkbench> Self = WeakSelf.Pin())
					{
						Self->ClosePanel(PanelId);
					}
					return FReply::Handled();
				})
				.OnCreatePanel_Lambda([WeakSelf](FName PanelId)
				{
					return Panels::MakePanel(PanelId, WeakSelf);
				})
				.OnGetPanelTitle_Static(&Panels::Title)
				.OnDockDrop_Lambda([WeakSelf](TSharedPtr<SFluxPrimeDockWell> TargetWell, EDockDropZone DropZone, TSharedPtr<FFluxPrimeDockDragDropOp> DragOp)
				{
					if (TSharedPtr<SWorkbench> Self = WeakSelf.Pin())
					{
						return Self->HandleDockDrop(TargetWell, DropZone, DragOp);
					}
					return FReply::Unhandled();
				})
				.OnLayoutChanged_Lambda([WeakSelf]()
				{
					if (TSharedPtr<SWorkbench> Self = WeakSelf.Pin())
					{
						Self->SaveLayout();
					}
				})
			]
		];

		Refresh();
		if (GEditor)
		{
			GEditor->RegisterForUndo(this);
		}
		ChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda(
			[this](UObject* Object, FPropertyChangedEvent&)
			{
				if (IsSessionRelevant(Object))
				{
					bStale = true;
				}
			});
	}

	SWorkbench::~SWorkbench()
	{
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ChangedHandle);
		if (GEditor)
		{
			GEditor->UnregisterForUndo(this);
		}
	}

	void SWorkbench::Tick(const FGeometry& Geometry, double Time, float Delta)
	{
		SCompoundWidget::Tick(Geometry, Time, Delta);
		if (bStale && GetVisibility().IsVisible() && Time - LastRefresh > 0.25)
		{
			bStale = false;
			LastRefresh = Time;
			Status->SetText(FText::FromString(TEXT("Checking...")));
			Refresh();
			if (Session->ActiveSelectedIdentity.IsValid())
			{
				SelectIdentity(Session->ActiveSelectedIdentity.Get());
			}
			else if (ActiveAnimationData.IsValid() && VATDetails.IsValid())
			{
				VATDetails->SetObject(ActiveAnimationData.Get(), /*bForceRefresh=*/true);
			}
		}
	}

	bool SWorkbench::IsPIE()
	{
		return GEditor && GEditor->PlayWorld != nullptr;
	}

	bool SWorkbench::IsLayoutLocked()
	{
		return GetDefault<UFluxPrimeWorkbenchUserSettings>()->bIsLayoutLocked;
	}

	void SWorkbench::ClosePanel(FName PanelId)
	{
		if (!RootDockNode.IsValid())
		{
			return;
		}

		RootDockNode->RemovePanelId(PanelId);
		RootDockNode = RootDockNode->PruneEmpty();

		if (!RootDockNode.IsValid())
		{
			RootDockNode = FFluxPrimeDockNode::CreateLeafWell({});
		}

		SaveLayout();
		RebuildDockSpace();
	}

	void SWorkbench::AddPanel(FName PanelId)
	{
		if (!RootDockNode.IsValid())
		{
			RootDockNode = FFluxPrimeDockNode::CreateLeafWell({ PanelId }, PanelId);
		}
		else if (FFluxPrimeDockNodePtr ExistingWell = RootDockNode->FindLeafWellContaining(PanelId))
		{
			ExistingWell->ActivePanelId = PanelId;
		}
		else if (FFluxPrimeDockNodePtr FirstWell = FFluxPrimeDockNode::FindFirstLeafWell(RootDockNode))
		{
			FirstWell->PanelIds.Add(PanelId);
			FirstWell->ActivePanelId = PanelId;
		}
		else
		{
			RootDockNode = FFluxPrimeDockNode::CreateLeafWell({ PanelId }, PanelId);
		}

		SaveLayout();
		RebuildDockSpace();
	}

	void SWorkbench::ResetLayout()
	{
		RootDockNode = CreateDefaultLayout();
		SaveLayout();
		RebuildDockSpace();
	}

	void SWorkbench::ToggleLayoutLock()
	{
		UFluxPrimeWorkbenchUserSettings* Settings = GetMutableDefault<UFluxPrimeWorkbenchUserSettings>();
		Settings->bIsLayoutLocked = !Settings->bIsLayoutLocked;
		Settings->SaveConfig();

		RebuildDockSpace();
	}

	FReply SWorkbench::HandleDockDrop(
		TSharedPtr<SFluxPrimeDockWell> TargetWell,
		EDockDropZone DropZone,
		TSharedPtr<FFluxPrimeDockDragDropOp> DragOp)
	{
		if (!RootDockNode.IsValid() || !TargetWell.IsValid() || !DragOp.IsValid() || DragOp->PanelId.IsNone())
		{
			return FReply::Unhandled();
		}

		if (IsLayoutLocked() || DropZone == EDockDropZone::None)
		{
			return FReply::Unhandled();
		}

		FFluxPrimeDockNodePtr TargetNode = TargetWell->GetDockNode();
		if (!TargetNode.IsValid() || TargetNode->NodeType != EDockNodeType::LeafWell)
		{
			return FReply::Unhandled();
		}

		const FName DraggedPanelId = DragOp->PanelId;
		FFluxPrimeDockNodePtr SourceNode = RootDockNode->FindLeafWellContaining(DraggedPanelId);
		const bool bSameWell = (SourceNode == TargetNode);

		if (bSameWell && SourceNode.IsValid() && SourceNode->PanelIds.Num() < 2)
		{
			return FReply::Unhandled();
		}

		if (SourceNode.IsValid())
		{
			SourceNode->RemovePanelId(DraggedPanelId);
			RootDockNode = RootDockNode->PruneEmpty();
		}

		if (!RootDockNode.IsValid())
		{
			RootDockNode = FFluxPrimeDockNode::CreateLeafWell({ DraggedPanelId }, DraggedPanelId);
		}
		else
		{
			if (!TargetNode.IsValid() || TargetNode->PanelIds.Num() == 0)
			{
				TargetNode = FFluxPrimeDockNode::FindFirstLeafWell(RootDockNode);
			}

			if (TargetNode.IsValid())
			{
				switch (DropZone)
				{
				case EDockDropZone::Center:
					if (!TargetNode->PanelIds.Contains(DraggedPanelId))
					{
						TargetNode->PanelIds.Add(DraggedPanelId);
					}
					TargetNode->ActivePanelId = DraggedPanelId;
					break;

				case EDockDropZone::Left:
				case EDockDropZone::Right:
				case EDockDropZone::Top:
				case EDockDropZone::Bottom:
					FFluxPrimeDockNode::SplitWell(RootDockNode, TargetNode, DraggedPanelId, DropZone);
					break;

				default:
					break;
				}
			}
		}

		SaveLayout();
		RebuildDockSpace();
		return FReply::Handled();
	}

	void SWorkbench::RebuildDockSpace()
	{
		if (DockSpace.IsValid())
		{
			DockSpace->SetRootNode(RootDockNode);
		}
	}

	FFluxPrimeDockNodePtr SWorkbench::LoadOrCreateDefaultLayout()
	{
		UFluxPrimeWorkbenchUserSettings* Settings = GetMutableDefault<UFluxPrimeWorkbenchUserSettings>();
		FString LayoutJsonStr = Settings->DockLayoutJson;

		if (LayoutJsonStr.IsEmpty())
		{
			GConfig->GetString(TEXT("FluxPrimeWorkbench"), TEXT("DockLayoutJson"), LayoutJsonStr, GEditorPerProjectIni);
			if (!LayoutJsonStr.IsEmpty())
			{
				Settings->DockLayoutJson = LayoutJsonStr;
				Settings->SaveConfig();
			}
		}

		if (!LayoutJsonStr.IsEmpty())
		{
			TSharedPtr<FJsonObject> JsonObj;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(LayoutJsonStr);
			if (FJsonSerializer::Deserialize(Reader, JsonObj) && JsonObj.IsValid())
			{
				FFluxPrimeDockNodePtr Loaded = FFluxPrimeDockNode::FromJson(JsonObj);
				if (Loaded.IsValid() && Loaded->HasAnyPanels())
				{
					return Loaded;
				}
			}
		}

		return CreateDefaultLayout();
	}

	FFluxPrimeDockNodePtr SWorkbench::CreateDefaultLayout()
	{
		// Left column (0.20): Configs (top) / Archetypes (bottom)
		FFluxPrimeDockNodePtr LeftColumn = FFluxPrimeDockNode::CreateSplit(
			Orient_Vertical,
			0.5f,
			FFluxPrimeDockNode::CreateLeafWell({ Panels::Configs }, Panels::Configs),
			FFluxPrimeDockNode::CreateLeafWell({ Panels::Archetypes }, Panels::Archetypes));

		// Center column (0.52): StateGraph (top, 0.55) / Identity & VAT (bottom, 0.45)
		FFluxPrimeDockNodePtr CenterColumn = FFluxPrimeDockNode::CreateSplit(
			Orient_Vertical,
			0.55f,
			FFluxPrimeDockNode::CreateLeafWell({ Panels::Graph }, Panels::Graph),
			FFluxPrimeDockNode::CreateLeafWell({ Panels::Inspector }, Panels::Inspector));

		// Right column (0.28): Details (top, 0.60) / Validator & Systems Order (bottom, 0.40)
		FFluxPrimeDockNodePtr RightColumn = FFluxPrimeDockNode::CreateSplit(
			Orient_Vertical,
			0.60f,
			FFluxPrimeDockNode::CreateLeafWell({ Panels::Details }, Panels::Details),
			FFluxPrimeDockNode::CreateLeafWell({ Panels::Diagnostics }, Panels::Diagnostics));

		FFluxPrimeDockNodePtr LeftCenter = FFluxPrimeDockNode::CreateSplit(
			Orient_Horizontal,
			0.20f / (0.20f + 0.52f),
			LeftColumn,
			CenterColumn);

		return FFluxPrimeDockNode::CreateSplit(
			Orient_Horizontal,
			(0.20f + 0.52f) / (0.20f + 0.52f + 0.28f),
			LeftCenter,
			RightColumn);
	}

	void SWorkbench::SaveLayout()
	{
		if (!RootDockNode.IsValid())
		{
			return;
		}

		TSharedRef<FJsonObject> JsonObj = RootDockNode->ToJson();
		FString OutputString;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputString);
		FJsonSerializer::Serialize(JsonObj, Writer);

		UFluxPrimeWorkbenchUserSettings* Settings = GetMutableDefault<UFluxPrimeWorkbenchUserSettings>();
		Settings->DockLayoutJson = OutputString;
		Settings->SaveConfig();
	}

	// ========================================================================
	// Panel Content Builders
	// ========================================================================

	TSharedRef<SWidget> SWorkbench::MakeConfigsPanel()
	{
		Configs.Reset();
		const TSharedRef<SWidget> Panel = MakeDropZone(true, SAssignNew(Configs, SScrollBox));
		FillConfigs();
		return Panel;
	}

	TSharedRef<SWidget> SWorkbench::MakeArchetypesPanel()
	{
		Catalog.Reset();
		const TSharedRef<SWidget> Panel = MakeDropZone(false, SAssignNew(Catalog, SScrollBox));
		FillCatalog();
		return Panel;
	}

	TSharedRef<SWidget> SWorkbench::MakeDetailsPanel()
	{
		return AssetDetails.ToSharedRef();
	}

	TSharedRef<SWidget> SWorkbench::MakeInspectorPanel()
	{
		return SNew(SSplitter)
			+ SSplitter::Slot().Value(0.7f)[Details.ToSharedRef()]
			+ SSplitter::Slot().Value(0.3f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(SButton)
						.Text(FText::FromString(TEXT("Bake VAT")))
						.ToolTipText(FText::FromString(TEXT("Configure lightmap UVs, bake VAT textures, sync clip frames, and update target Material Instances.")))
						.IsEnabled_Lambda([this] { return !IsPIE() && ActiveAnimationData.IsValid(); })
						.OnClicked_Lambda([this]
						{
							if (IsPIE() || !ActiveAnimationData.IsValid())
							{
								return FReply::Handled();
							}
							const FFluxPrimeVATBakeResult BakeResult = FFluxPrimeVATBakeService::BakeVAT(
								ActiveAnimationData.Get(),
								FFluxPrimeVATBakeOptions::FromSettings());
							RefreshSessionDetails();
							if (Status.IsValid())
							{
								Status->SetText(FText::FromString(BakeResult.ToSummary()));
							}
							if (!BakeResult.bSucceeded || !BakeResult.Warnings.IsEmpty())
							{
								FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(BakeResult.ToSummary()));
							}
							return FReply::Handled();
						})
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(SButton)
						.Text(FText::FromString(TEXT("Build & Bake VAT LODs")))
						.ToolTipText(FText::FromString(TEXT("Build StaticMesh LODs, provision VAT/LOD<n>/ assets, wire per-LOD Material Slots, and bake Bone-mode VAT per LOD (falls back to single-LOD Bake VAT when LODSettings is empty). Note: the current automation version only supports 1 material per model.")))
						.IsEnabled_Lambda([this] { return !IsPIE() && ActiveAnimationData.IsValid(); })
						.OnClicked_Lambda([this]
						{
							if (IsPIE() || !ActiveAnimationData.IsValid())
							{
								return FReply::Handled();
							}
							FFluxPrimeVATLODResult LODResult;
							if (!FluxPrimeAuthoringMenus::RunBuildAndBakeVATLODsWithPrompt(ActiveAnimationData.Get(), LODResult))
							{
								return FReply::Handled();
							}
							if (LODResult.bSucceeded && !LODResult.CreatedAssets.IsEmpty())
							{
								FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get().SyncBrowserToAssets(LODResult.CreatedAssets);
							}
							RefreshSessionDetails();
							if (Status.IsValid())
							{
								Status->SetText(FText::FromString(LODResult.ToSummary()));
							}
							if (!LODResult.bSucceeded || !LODResult.Warnings.IsEmpty())
							{
								FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(LODResult.ToSummary()));
							}
							return FReply::Handled();
						})
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SButton)
						.Text(FText::FromString(TEXT("Create VAT Bundle")))
						.ToolTipText(FText::FromString(TEXT("Create an Animation DataAsset, shared BonePosition/BoneRotation textures in VAT/, and LOD0 BoneWeight + Material Instance in VAT/LOD0/.")))
						.IsEnabled_Lambda([] { return !IsPIE(); })
						.OnClicked_Lambda([this]
						{
							if (IsPIE())
							{
								return FReply::Handled();
							}
							TWeakPtr<SWorkbench> WeakWorkbench = SharedThis(this);
							FluxPrimeAuthoringMenus::OpenVATBundleDialog([WeakWorkbench](UFluxPrimeAnimationData* CreatedVAT)
							{
								if (const auto Workbench = WeakWorkbench.Pin())
								{
									Workbench->ActiveAnimationData = CreatedVAT;
									if (Workbench->VATDetails.IsValid())
									{
										Workbench->VATDetails->SetObject(CreatedVAT);
									}
									Workbench->RefreshSessionDetails();
									if (Workbench->Status.IsValid() && CreatedVAT)
									{
										Workbench->Status->SetText(FText::FromString(
											FString::Printf(TEXT("Created VAT bundle '%s'."), *CreatedVAT->GetName())));
									}
								}
							});
							return FReply::Handled();
						})
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(4.0f, 0.0f, 4.0f, 2.0f)
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Text(FText::FromString(TEXT("Multi-LOD VAT automation supports Bone mode and 1 material per model.")))
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				[
					VATDetails.ToSharedRef()
				]
			];
	}

	TSharedRef<SWidget> SWorkbench::MakeGraphPanel()
	{
		if (!GraphPanel.IsValid())
		{
			GraphPanel = SNew(SFluxPrimeStateGraphPanel)
				.Session(Session);
		}
		if (Session->ActiveSelectedIdentity.IsValid())
		{
			GraphPanel->SetIdentity(Session->ActiveSelectedIdentity->StateIdentity.Get(),
				Session->ActiveSelectedIdentity->GetDomainName());
		}
		return GraphPanel.ToSharedRef();
	}

	TSharedRef<SWidget> SWorkbench::MakeDiagnosticsPanel()
	{
		Diagnostics.Reset();
		SAssignNew(Diagnostics, SScrollBox);
		FillDiagnostics();
		return Diagnostics.ToSharedRef();
	}

	void SWorkbench::FillConfigs()
	{
		if (!Configs.IsValid())
		{
			return;
		}
		Configs->ClearChildren();
		Configs->AddSlot()
		.Padding(FMargin(2.0f, 2.0f, 2.0f, 6.0f))
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Text(FText::FromString(TEXT("Workspace configs: drop or pick Module, DataStore, Systems, Debug or Catalog assets.")))
		];
		AddConfigSlot(Configs, TEXT("Module"), EFluxPrimeConfigSlot::Module);
		AddConfigSlot(Configs, TEXT("DataStore"), EFluxPrimeConfigSlot::DataStore);
		AddConfigSlot(Configs, TEXT("Systems"), EFluxPrimeConfigSlot::Systems);
		AddConfigSlot(Configs, TEXT("Debug"), EFluxPrimeConfigSlot::Debug);
		AddConfigSlot(Configs, TEXT("Catalog"), EFluxPrimeConfigSlot::Catalog);
	}

	void SWorkbench::FillCatalog()
	{
		if (!Catalog.IsValid())
		{
			return;
		}
		Catalog->ClearChildren();
		Catalog->AddSlot()
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Text(FText::FromString(TEXT("Archetypes and drafts: drop Identity, Catalog, State or Animation Data assets here.")))
		];
		Catalog->AddSlot()
		[
			SNew(SButton)
			.Text(FText::FromString(TEXT("Create Draft")))
			.IsEnabled_Lambda([] { return !IsPIE(); })
			.OnClicked_Lambda([this]
			{
				if (IsPIE())
				{
					return FReply::Handled();
				}
				TWeakPtr<FFluxPrimeWorkbenchSession> WeakSession = Session;
				FluxPrimeAuthoringMenus::OpenDraftDialog([WeakSession](UFluxPrimeBaseEntityConfiguration* Identity)
				{
					if (const auto ActiveSession = WeakSession.Pin())
					{
						ActiveSession->AddAsset(Identity);
					}
				});
				return FReply::Handled();
			})
		];
		Catalog->AddSlot()
		[
			SNew(SButton)
			.Text(FText::FromString(TEXT("Register selected draft")))
			.IsEnabled_Lambda([this]
			{
				return !IsPIE() && Session->TargetCatalog.IsValid() && Session->ActiveSelectedIdentity.IsValid() &&
					!Session->TargetCatalog->ArchetypeEntityCatalog.ContainsByPredicate([this](const FFluxPrimeArchetypeEntityCatalog& Entry)
					{
						return Entry.EntityIdentity == Session->ActiveSelectedIdentity.Get();
					});
			})
			.OnClicked_Lambda([this]
			{
				if (IsPIE())
				{
					return FReply::Handled();
				}
				TWeakPtr<SWorkbench> WeakWorkbench = SharedThis(this);
				FluxPrimeAuthoringMenus::OpenRegistrationDialog(
					Session->ActiveSelectedIdentity.Get(),
					[WeakWorkbench]
					{
						const auto Workbench = WeakWorkbench.Pin();
						return Workbench ? Workbench->ResolveContext() : FFluxPrimeResolvedProfile();
					},
					[WeakWorkbench]
					{
						if (const auto Workbench = WeakWorkbench.Pin())
						{
							Workbench->RefreshSessionDetails();
						}
					});
				return FReply::Handled();
			})
		];

		for (const auto Identity : Session->WorkspaceIdentities)
		{
			if (!Identity.IsValid())
			{
				continue;
			}
			const bool bRegistered = Session->TargetCatalog.IsValid() && Session->TargetCatalog->ArchetypeEntityCatalog.ContainsByPredicate(
				[Identity](const FFluxPrimeArchetypeEntityCatalog& Entry)
				{
					return Entry.EntityIdentity == Identity.Get();
				});

			Catalog->AddSlot()
			[
				SNew(SButton)
				.Text(FText::FromString(FString::Printf(TEXT("%s [%s]"),
					*Identity->GetName(), bRegistered ? TEXT("Catalog") : TEXT("Draft"))))
				.OnClicked_Lambda([this, Identity]
				{
					SelectIdentity(Identity.Get());
					return FReply::Handled();
				})
			];
		}
	}

	void SWorkbench::FillDiagnostics()
	{
		if (!Diagnostics.IsValid())
		{
			return;
		}
		Diagnostics->ClearChildren();

		const auto Context = ResolveContext();
		const auto Report = Session->Validate();
		if (Status.IsValid())
		{
			Status->SetText(FText::FromString(Report.HasErrors()
				? TEXT("Configuration validation failed.")
				: TEXT("Configuration validation passed. PIE behavior has not been tested.")));
		}

		for (const auto& Diagnostic : Report.Diagnostics)
		{
			Diagnostics->AddSlot()
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text(FText::FromString(FString::Printf(TEXT("[%s/%s] %s %s"),
					*FluxPrimeEditor::SeverityToString(Diagnostic.Severity),
					*FluxPrimeEditor::RoleToString(Diagnostic.Role),
					*Diagnostic.Code.ToString(),
					*Diagnostic.Message)))
			];
		}

		if (!Context.EntityCatalog)
		{
			return;
		}

		for (int32 Index = 0; Index < Context.EntityCatalog->ArchetypeEntityCatalog.Num(); ++Index)
		{
			TWeakObjectPtr<UFluxPrimeBaseEntityConfiguration> Identity = Context.EntityCatalog->ArchetypeEntityCatalog[Index].EntityIdentity;
			const int32 Pool = Context.EntityCatalog->ArchetypeEntityCatalog[Index].TotalEntityOnPool;
			Diagnostics->AddSlot()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)
				[
					SNew(SButton)
					.Text(FText::FromString(FString::Printf(TEXT("%d: %s (pool %d)"), Index, *GetNameSafe(Identity.Get()), Pool)))
					.OnClicked_Lambda([this, Identity]
					{
						SelectIdentity(Identity.Get());
						return FReply::Handled();
					})
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(FText::FromString(TEXT("Up")))
					.IsEnabled_Lambda([] { return !IsPIE(); })
					.OnClicked_Lambda([this, Index]
					{
						MoveCatalog(Index, Index - 1);
						return FReply::Handled();
					})
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(FText::FromString(TEXT("Down")))
					.IsEnabled_Lambda([] { return !IsPIE(); })
					.OnClicked_Lambda([this, Index]
					{
						MoveCatalog(Index, Index + 1);
						return FReply::Handled();
					})
				]
			];
		}
	}

	void SWorkbench::Refresh()
	{
		FillConfigs();
		FillCatalog();
		FillDiagnostics();
	}

	void SWorkbench::InspectAsset(UObject* Asset)
	{
		Session->ActiveInspectedObject = Asset;
		if (AssetDetails.IsValid())
		{
			AssetDetails->SetObject(Asset);
		}

		if (Asset && RootDockNode.IsValid())
		{
			if (FFluxPrimeDockNodePtr Well = RootDockNode->FindLeafWellContaining(Panels::Details))
			{
				if (Well->ActivePanelId != Panels::Details)
				{
					Well->ActivePanelId = Panels::Details;
					RebuildDockSpace();
				}
			}
			else
			{
				AddPanel(Panels::Details);
			}
		}
	}

	void SWorkbench::SelectIdentity(UFluxPrimeBaseEntityConfiguration* Identity)
	{
		Session->ActiveSelectedIdentity = Identity;
		Session->ActiveInspectedObject = Identity;
		Details->SetObject(Identity);

		UFluxPrimeAnimationData* Animation = nullptr;
		if (Identity)
		{
			TArray<FFluxPrimeConfigReference> References;
			Identity->GetConfigurationReferences(References);
			for (const FFluxPrimeConfigReference& Ref : References)
			{
				if ((Ref.Slot == FName(TEXT("Animation")) ||
					Ref.ExpectedClass == FSoftClassPath(UFluxPrimeAnimationData::StaticClass())) &&
					Ref.Asset.IsValid())
				{
					Animation = Cast<UFluxPrimeAnimationData>(Ref.Asset.TryLoad());
					break;
				}
			}
		}
		ActiveAnimationData = Animation;
		VATDetails->SetObject(Animation, /*bForceRefresh=*/true);

		if (GraphPanel.IsValid())
		{
			GraphPanel->SetIdentity(Identity ? Identity->StateIdentity.Get() : nullptr,
				Identity ? Identity->GetDomainName() : NAME_None);
		}
	}

	void SWorkbench::PreviewSystems()
	{
		SystemPreview = FFluxPrimeOrderingService::PreviewSystemOrder(ResolveContext());
		if (!SystemPreview.bSucceeded)
		{
			Status->SetText(FText::FromString(FString::Printf(TEXT("Auto-sort preview rejected: %s"), *SystemPreview.Error)));
			return;
		}
		FString Order;
		for (int32 Index = 0; Index < SystemPreview.Labels.Num(); ++Index)
		{
			Order += FString::Printf(TEXT("%d. %s\n"), Index, *SystemPreview.Labels[Index]);
		}
		Status->SetText(FText::FromString(FString::Printf(
			TEXT("Auto-sort preview: server %s, client %s.\n%s"),
			SystemPreview.Server.HasErrors() ? TEXT("fails") : TEXT("passes"),
			SystemPreview.Client.HasErrors() ? TEXT("fails") : TEXT("passes"),
			*Order)));
	}

	void SWorkbench::ApplySystems()
	{
		if (FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(TEXT("Apply the previewed system order?"))) != EAppReturnType::Yes)
		{
			return;
		}
		FString Error;
		const bool bApplied = FFluxPrimeOrderingService::ApplySystemOrder(ResolveContext(), SystemPreview, Error);
		SystemPreview = FFluxPrimeOrderPreview();
		Status->SetText(FText::FromString(bApplied ? TEXT("System order applied. Undo restores the previous order.") : Error));
		Refresh();
	}

	void SWorkbench::MoveCatalog(int32 FromIndex, int32 ToIndex)
	{
		const auto Context = ResolveContext();
		const auto Preview = FFluxPrimeOrderingService::PreviewCatalogReorder(Context, FromIndex, ToIndex);
		if (!Preview.bSucceeded)
		{
			Status->SetText(FText::FromString(FString::Printf(TEXT("Catalog reorder rejected: %s"), *Preview.Error)));
			return;
		}
		FString Ordinals = TEXT("New ordinals:\n");
		for (const FString& Label : Preview.Labels)
		{
			Ordinals += Label + TEXT("\n");
		}
		if (FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(
			FString::Printf(TEXT("%s\nCrowdType and global state ids depend on catalog order. Apply?"), *Ordinals))) != EAppReturnType::Yes)
		{
			return;
		}
		FString Error;
		const bool bApplied = FFluxPrimeOrderingService::ApplyCatalogReorder(Context, Preview, Error);
		Status->SetText(FText::FromString(bApplied ? TEXT("Catalog reordered. Undo restores the previous ordinals.") : Error));
		Refresh();
	}

	TSharedRef<SWidget> SWorkbench::MakeDropZone(bool bConfigs, TSharedRef<SWidget> Content)
	{
		return SNew(SDropTarget)
			.OnAllowDrop_Lambda([bConfigs](TSharedPtr<FDragDropOperation> Operation)
			{
				if (IsPIE() || !Operation || !Operation->IsOfType<FAssetDragDropOp>())
				{
					return false;
				}
				const auto Assets = StaticCastSharedPtr<FAssetDragDropOp>(Operation);
				return !Assets->GetAssets().IsEmpty() && Assets->GetAssets().ContainsByPredicate(
					[bConfigs](const FAssetData& Asset)
					{
						return AcceptsClass(Asset.GetClass(), bConfigs);
					});
			})
			.OnDropped_Lambda([this, bConfigs](const FGeometry&, const FDragDropEvent& Event)
			{
				const auto Operation = Event.GetOperationAs<FAssetDragDropOp>();
				if (IsPIE() || !Operation)
				{
					return FReply::Unhandled();
				}
				bool bAccepted = false;
				for (const FAssetData& Asset : Operation->GetAssets())
				{
					if (AcceptsClass(Asset.GetClass(), bConfigs))
					{
						bAccepted |= Session->AddAsset(Asset.GetAsset());
					}
				}
				if (!bAccepted)
				{
					return FReply::Unhandled();
				}
				Refresh();
				if (auto* Identity = Cast<UFluxPrimeBaseEntityConfiguration>(Session->ActiveInspectedObject.Get()))
				{
					SelectIdentity(Identity);
				}
				else
				{
					InspectAsset(Session->ActiveInspectedObject.Get());
				}
				return FReply::Handled();
			})
			[
				Content
			];
	}

	FFluxPrimeResolvedProfile SWorkbench::ResolveContext() const
	{
		return Session->ResolveContext();
	}

	void SWorkbench::AddConfigSlot(TSharedPtr<SScrollBox> Into, const TCHAR* Label, const EFluxPrimeConfigSlot Slot)
	{
		const FString LabelStr(Label);
		UClass* const AllowedClass = FFluxPrimeWorkbenchSession::GetAllowedClassForConfigSlot(Slot);

		Into->AddSlot()
		.Padding(FMargin(2.0f, 2.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
				[
					SNew(SBox)
					.MinDesiredWidth(72.0f)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
						.ContentPadding(FMargin(4.0f, 2.0f))
						.IsEnabled_Lambda([this, Slot]
						{
							return Session.IsValid() && Session->GetEffectiveConfigSlotAsset(Slot) != nullptr;
						})
						.ToolTipText_Lambda([this, Slot, LabelStr]
						{
							const UObject* Effective = Session.IsValid() ? Session->GetEffectiveConfigSlotAsset(Slot) : nullptr;
							if (!Effective)
							{
								return FText::FromString(FString::Printf(TEXT("No %s config assigned."), *LabelStr));
							}
							if (Session->IsConfigSlotInherited(Slot))
							{
								return FText::FromString(FString::Printf(
									TEXT("Inherited from Module (%s). Click to inspect in Workbench Details."),
									*Effective->GetName()));
							}
							return FText::FromString(FString::Printf(
								TEXT("Click to inspect %s in Workbench Details."), *Effective->GetName()));
						})
						.OnClicked_Lambda([this, Slot]
						{
							if (Session.IsValid())
							{
								if (UObject* Effective = Session->GetEffectiveConfigSlotAsset(Slot))
								{
									InspectAsset(Effective);
								}
							}
							return FReply::Handled();
						})
						[
							SNew(STextBlock)
							.Text(FText::FromString(LabelStr))
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
						]
					]
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(SObjectPropertyEntryBox)
					.AllowedClass(AllowedClass)
					.DisplayThumbnail(false)
					.DisplayCompactSize(true)
					.AllowClear(true)
					.EnableContentPicker(true)
					.DisplayBrowse(true)
					.DisplayUseSelected(false)
					.IsEnabled_Lambda([] { return !IsPIE(); })
					.ToolTipText_Lambda([this, Slot, LabelStr]
					{
						if (Session.IsValid() && Session->IsConfigSlotInherited(Slot))
						{
							const UObject* Effective = Session->GetEffectiveConfigSlotAsset(Slot);
							return FText::FromString(FString::Printf(
								TEXT("Inherited from Module (%s). Pick an asset to set an explicit override."),
								Effective ? *Effective->GetName() : TEXT("None")));
						}
						return FText::FromString(FString::Printf(TEXT("Pick or drop a %s asset."), *LabelStr));
					})
					.ObjectPath_Lambda([this, Slot]() -> FString
					{
						const UObject* Effective = Session.IsValid() ? Session->GetEffectiveConfigSlotAsset(Slot) : nullptr;
						return Effective ? Effective->GetPathName() : FString();
					})
					.OnObjectChanged_Lambda([this, Slot](const FAssetData& AssetData)
					{
						if (IsPIE() || !Session.IsValid())
						{
							return;
						}

						UObject* const PrevEffective = Session->GetEffectiveConfigSlotAsset(Slot);
						UObject* const NewAsset = AssetData.IsValid() ? AssetData.GetAsset() : nullptr;

						if (NewAsset)
						{
							if (Session->SetConfigSlotAsset(Slot, NewAsset))
							{
								Refresh();
								InspectAsset(NewAsset);
							}
							return;
						}

						const bool bWasInspectingCleared = PrevEffective && Session->ActiveInspectedObject.Get() == PrevEffective;
						Session->SetConfigSlotAsset(Slot, nullptr);
						UObject* const NextEffective = Session->GetEffectiveConfigSlotAsset(Slot);
						if (bWasInspectingCleared)
						{
							InspectAsset(NextEffective);
						}
						Refresh();
					})
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(2.0f, 0.0f, 0.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
					.ContentPadding(FMargin(4.0f, 2.0f))
					.IsEnabled_Lambda([this, Slot]
					{
						return !IsPIE() && Session.IsValid() && Session->GetExplicitConfigSlotAsset(Slot) != nullptr;
					})
					.ToolTipText(FText::FromString(TEXT("Clear this explicit slot. DataStore and Systems fall back to the loaded Module.")))
					.OnClicked_Lambda([this, Slot]
					{
						if (IsPIE() || !Session.IsValid())
						{
							return FReply::Handled();
						}
						UObject* const PrevEffective = Session->GetEffectiveConfigSlotAsset(Slot);
						const bool bWasInspectingCleared = PrevEffective && Session->ActiveInspectedObject.Get() == PrevEffective;
						Session->SetConfigSlotAsset(Slot, nullptr);
						UObject* const NextEffective = Session->GetEffectiveConfigSlotAsset(Slot);
						if (bWasInspectingCleared)
						{
							InspectAsset(NextEffective);
						}
						Refresh();
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("X")))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
					]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(76.0f, 0.0f, 0.0f, 0.0f))
			[
				SNew(STextBlock)
				.Visibility_Lambda([this, Slot]
				{
					return (Session.IsValid() && Session->IsConfigSlotInherited(Slot))
						? EVisibility::Visible
						: EVisibility::Collapsed;
				})
				.Text(FText::FromString(TEXT("Inherited from Module")))
				.Font(FCoreStyle::GetDefaultFontStyle("Italic", 8))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
		];
	}

	bool SWorkbench::AcceptsClass(const UClass* Class, bool bConfigs)
	{
		if (!Class)
		{
			return false;
		}
		if (Class->IsChildOf(UFluxPrimeEntityCatalogConfiguration::StaticClass()))
		{
			return true;
		}
		if (bConfigs)
		{
			return Class->IsChildOf(UFluxPrimeModuleConfiguration::StaticClass()) ||
				Class->IsChildOf(UFluxPrimeDataStoreConfiguration::StaticClass()) ||
				Class->IsChildOf(UFluxPrimeSystemsConfiguration::StaticClass()) ||
				Class->IsChildOf(UFluxPrimeDebugConfiguration::StaticClass());
		}
		return Class->IsChildOf(UFluxPrimeBaseEntityConfiguration::StaticClass()) ||
			Class->IsChildOf(UFluxPrimeStateConfiguration::StaticClass()) ||
			Class->IsChildOf(UFluxPrimeAnimationData::StaticClass());
	}

	bool SWorkbench::IsSessionRelevant(const UObject* Object) const
	{
		if (!Object || !Session.IsValid())
		{
			return false;
		}
		const UPackage* Package = Object->GetOutermost();
		auto Same = [Object, Package](const UObject* Asset)
		{
			return Asset && (Asset == Object || Asset->GetOutermost() == Package);
		};
		if (Same(Session->ModuleConfig.Get()) || Same(Session->DataStoreOverride.Get()) ||
			Same(Session->SystemsConfigOverride.Get()) || Same(Session->DebugConfig.Get()) ||
			Same(Session->TargetCatalog.Get()) || Same(ActiveAnimationData.Get()) ||
			Same(Session->ActiveInspectedObject.Get()))
		{
			return true;
		}
		const FSoftObjectPath ObjectPath(Object);
		const FName PackageName = Package ? Package->GetFName() : NAME_None;
		for (const auto& Identity : Session->WorkspaceIdentities)
		{
			const UFluxPrimeBaseEntityConfiguration* IdentityPtr = Identity.Get();
			if (!IdentityPtr)
			{
				continue;
			}
			if (Same(IdentityPtr) || Same(IdentityPtr->StateIdentity.Get()))
			{
				return true;
			}
			TArray<FFluxPrimeConfigReference> References;
			IdentityPtr->GetConfigurationReferences(References);
			for (const FFluxPrimeConfigReference& Ref : References)
			{
				if (Ref.Asset.IsValid()
					&& (Ref.Asset == ObjectPath || (PackageName != NAME_None && Ref.Asset.GetLongPackageFName() == PackageName)))
				{
					return true;
				}
			}
		}
		return false;
	}

	void SWorkbench::RefreshSessionDetails()
	{
		SystemPreview = FFluxPrimeOrderPreview();
		AssetDetails->ForceRefresh();
		Details->ForceRefresh();
		VATDetails->ForceRefresh();
		if (GraphPanel.IsValid())
		{
			GraphPanel->ForceRefreshInspector();
		}
		bStale = true;
	}

	TSharedRef<SWidget> SWorkbench::MakePanelsMenu()
	{
		FMenuBuilder Menu(true, nullptr);
		for (const FName Id : Panels::All())
		{
			bool bIsOpen = false;
			if (RootDockNode.IsValid())
			{
				TArray<FName> AllIds;
				RootDockNode->CollectAllPanelIds(AllIds);
				bIsOpen = AllIds.Contains(Id);
			}

			const FText Label = FText::FromString(FString::Printf(
				TEXT("%s %s"),
				bIsOpen ? TEXT("[x]") : TEXT("[ ]"),
				*Panels::Title(Id).ToString()));

			Menu.AddMenuEntry(
				Label,
				FText::GetEmpty(),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this, Id, bIsOpen]
				{
					if (bIsOpen)
					{
						if (RootDockNode.IsValid())
						{
							if (FFluxPrimeDockNodePtr Well = RootDockNode->FindLeafWellContaining(Id))
							{
								Well->ActivePanelId = Id;
								SaveLayout();
								RebuildDockSpace();
							}
						}
						return;
					}
					AddPanel(Id);
				})));
		}

		Menu.AddMenuSeparator();
		Menu.AddMenuEntry(
			FText::FromString(TEXT("Reset Default Layout")),
			FText::GetEmpty(),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([this]
			{
				ResetLayout();
			})));

		return Menu.MakeWidget();
	}
}