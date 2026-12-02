#include "Workbench/FluxPrimeDockSpace.h"
#include "Settings/FluxPrimeWorkbenchUserSettings.h"
#include "Styling/AppStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace FluxPrimeWorkbench
{
	// ========================================================================
	// SFluxPrimeDockWell
	// ========================================================================

	void SFluxPrimeDockWell::Construct(const FArguments& Args)
	{
		DockNode = Args._DockNode;
		OnCloseTabCallback = Args._OnCloseTab;
		OnCreatePanelCallback = Args._OnCreatePanel;
		OnGetPanelTitleCallback = Args._OnGetPanelTitle;
		OnDockDropCallback = Args._OnDockDrop;
		OnTabSelectionChangedCallback = Args._OnTabSelectionChanged;
		DropZonePreview = EDockDropZone::None;

		ChildSlot
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
			.Padding(1.0f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
						.BorderBackgroundColor(FLinearColor(0.05f, 0.05f, 0.05f, 1.0f))
						.Padding(FMargin(2.0f, 2.0f, 2.0f, 0.0f))
						[
							SAssignNew(TabStripBox, SHorizontalBox)
						]
					]
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					[
						SAssignNew(ContentBox, SBox)
						.Clipping(EWidgetClipping::ClipToBounds)
					]
				]
				+ SOverlay::Slot()
				[
					SAssignNew(DropPreviewBorder, SBorder)
					.Visibility(EVisibility::Collapsed)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.15f, 0.55f, 1.0f, 0.28f))
					.Padding(0.0f)
				]
			]
		];

		RebuildTabStrip();
	}

	void SFluxPrimeDockWell::RebuildTabStrip()
	{
		if (!DockNode.IsValid() || DockNode->NodeType != EDockNodeType::LeafWell)
		{
			return;
		}

		TabStripBox->ClearChildren();

		for (const FName& PanelId : DockNode->PanelIds)
		{
			const bool bIsActive = (PanelId == DockNode->ActivePanelId);
			const FText TabTitle = OnGetPanelTitleCallback.IsBound()
				? OnGetPanelTitleCallback.Execute(PanelId)
				: FText::FromName(PanelId);

			TabStripBox->AddSlot()
				.AutoWidth()
				.Padding(FMargin(0.0f, 0.0f, 2.0f, 0.0f))
				[
					MakeTabButton(PanelId, TabTitle, bIsActive)
				];
		}

		UpdateActiveContent();
	}

	void SFluxPrimeDockWell::UpdateActiveContent()
	{
		if (!DockNode.IsValid() || DockNode->PanelIds.Num() == 0)
		{
			ContentBox->SetContent(SNew(SBox));
			return;
		}

		int32 ActiveIndex = DockNode->PanelIds.IndexOfByPredicate([this](const FName& Id)
		{
			return Id == DockNode->ActivePanelId;
		});
		if (ActiveIndex == INDEX_NONE)
		{
			ActiveIndex = 0;
			DockNode->ActivePanelId = DockNode->PanelIds[0];
		}

		if (OnCreatePanelCallback.IsBound())
		{
			TSharedRef<SWidget> PanelContent = OnCreatePanelCallback.Execute(DockNode->PanelIds[ActiveIndex]);
			ContentBox->SetContent(PanelContent);
		}
		else
		{
			ContentBox->SetContent(SNew(SBox));
		}
	}

	FReply SFluxPrimeDockWell::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
	{
		if (IsLayoutLocked())
		{
			return FReply::Unhandled();
		}

		if (TSharedPtr<FFluxPrimeDockDragDropOp> DragOp = DragDropEvent.GetOperationAs<FFluxPrimeDockDragDropOp>())
		{
			const bool bIsSameWell = (DragOp->SourceWell.Pin().Get() == this);
			if (bIsSameWell && (!DockNode.IsValid() || DockNode->PanelIds.Num() < 2))
			{
				if (DropZonePreview != EDockDropZone::None)
				{
					DropZonePreview = EDockDropZone::None;
					UpdateDropPreview(MyGeometry);
				}
				return FReply::Handled();
			}

			const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(DragDropEvent.GetScreenSpacePosition());
			const FVector2D Size = MyGeometry.GetLocalSize();
			const EDockDropZone NewZone = ComputeDropZone(LocalPos, Size);

			if (NewZone != DropZonePreview)
			{
				DropZonePreview = NewZone;
				UpdateDropPreview(MyGeometry);
			}
			return FReply::Handled();
		}
		return FReply::Unhandled();
	}

	void SFluxPrimeDockWell::OnDragLeave(const FDragDropEvent& DragDropEvent)
	{
		DropZonePreview = EDockDropZone::None;
		if (DropPreviewBorder.IsValid())
		{
			DropPreviewBorder->SetVisibility(EVisibility::Collapsed);
		}
	}

	FReply SFluxPrimeDockWell::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
	{
		DropZonePreview = EDockDropZone::None;
		if (DropPreviewBorder.IsValid())
		{
			DropPreviewBorder->SetVisibility(EVisibility::Collapsed);
		}

		if (IsLayoutLocked())
		{
			return FReply::Unhandled();
		}

		if (TSharedPtr<FFluxPrimeDockDragDropOp> DragOp = DragDropEvent.GetOperationAs<FFluxPrimeDockDragDropOp>())
		{
			if (OnDockDropCallback.IsBound())
			{
				const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(DragDropEvent.GetScreenSpacePosition());
				const FVector2D Size = MyGeometry.GetLocalSize();
				const EDockDropZone DropZone = ComputeDropZone(LocalPos, Size);
				return OnDockDropCallback.Execute(SharedThis(this), DropZone, DragOp);
			}
		}
		return FReply::Unhandled();
	}

	TSharedRef<SWidget> SFluxPrimeDockWell::MakeTabButton(FName PanelId, const FText& Title, bool bIsActive)
	{
		return SNew(SFluxPrimeTabButton)
			.PanelId(PanelId)
			.Title(Title)
			.bIsActive(bIsActive)
			.bIsLayoutLocked(IsLayoutLocked())
			.OnActivateTab(FSimpleDelegate::CreateLambda([this, PanelId]()
			{
				if (DockNode.IsValid() && DockNode->ActivePanelId != PanelId)
				{
					DockNode->ActivePanelId = PanelId;
					RebuildTabStrip();
					OnTabSelectionChangedCallback.ExecuteIfBound();
				}
			}))
			.OnCloseTab(OnCloseTabCallback)
			.OnDragDetected(this, &SFluxPrimeDockWell::OnTabDragDetected);
	}

	FReply SFluxPrimeDockWell::OnTabDragDetected(FName PanelId)
	{
		if (IsLayoutLocked())
		{
			return FReply::Unhandled();
		}

		const FText TabTitle = OnGetPanelTitleCallback.IsBound()
			? OnGetPanelTitleCallback.Execute(PanelId)
			: FText::FromName(PanelId);

		TSharedRef<FFluxPrimeDockDragDropOp> DragOp = FFluxPrimeDockDragDropOp::New(PanelId, TabTitle, SharedThis(this));
		return FReply::Handled().BeginDragDrop(DragOp);
	}

	EDockDropZone SFluxPrimeDockWell::ComputeDropZone(const FVector2D& LocalPos, const FVector2D& Size)
	{
		const float LeftThreshold = Size.X * 0.25f;
		const float RightThreshold = Size.X * 0.75f;
		const float TopThreshold = Size.Y * 0.25f;
		const float BottomThreshold = Size.Y * 0.75f;

		if (LocalPos.X < LeftThreshold)
		{
			return EDockDropZone::Left;
		}
		if (LocalPos.X > RightThreshold)
		{
			return EDockDropZone::Right;
		}
		if (LocalPos.Y < TopThreshold)
		{
			return EDockDropZone::Top;
		}
		if (LocalPos.Y > BottomThreshold)
		{
			return EDockDropZone::Bottom;
		}
		return EDockDropZone::Center;
	}

	void SFluxPrimeDockWell::UpdateDropPreview(const FGeometry& MyGeometry)
	{
		if (!DropPreviewBorder.IsValid())
		{
			return;
		}

		if (DropZonePreview == EDockDropZone::None)
		{
			DropPreviewBorder->SetVisibility(EVisibility::Collapsed);
			return;
		}

		DropPreviewBorder->SetVisibility(EVisibility::HitTestInvisible);
		const FVector2D Size = MyGeometry.GetLocalSize();

		FMargin Margin;
		switch (DropZonePreview)
		{
		case EDockDropZone::Left:
			Margin = FMargin(0.0f, 0.0f, Size.X * 0.5f, 0.0f);
			break;
		case EDockDropZone::Right:
			Margin = FMargin(Size.X * 0.5f, 0.0f, 0.0f, 0.0f);
			break;
		case EDockDropZone::Top:
			Margin = FMargin(0.0f, 0.0f, 0.0f, Size.Y * 0.5f);
			break;
		case EDockDropZone::Bottom:
			Margin = FMargin(0.0f, Size.Y * 0.5f, 0.0f, 0.0f);
			break;
		case EDockDropZone::Center:
		default:
			Margin = FMargin(4.0f);
			break;
		}
		DropPreviewBorder->SetPadding(Margin);
	}

	bool SFluxPrimeDockWell::IsLayoutLocked()
	{
		return GetDefault<UFluxPrimeWorkbenchUserSettings>()->bIsLayoutLocked;
	}

	// ========================================================================
	// SFluxPrimeDockSpace
	// ========================================================================

	void SFluxPrimeDockSpace::Construct(const FArguments& Args)
	{
		RootNode = Args._RootNode;
		OnCloseTabCallback = Args._OnCloseTab;
		OnCreatePanelCallback = Args._OnCreatePanel;
		OnGetPanelTitleCallback = Args._OnGetPanelTitle;
		OnDockDropCallback = Args._OnDockDrop;
		OnLayoutChangedCallback = Args._OnLayoutChanged;

		RebuildDockTree();
	}

	void SFluxPrimeDockSpace::SetRootNode(const TSharedPtr<FFluxPrimeDockNode>& InRootNode)
	{
		RootNode = InRootNode;
		RebuildDockTree();
	}

	void SFluxPrimeDockSpace::RebuildDockTree()
	{
		if (!RootNode.IsValid())
		{
			ChildSlot.DetachWidget();
			return;
		}

		ChildSlot
		[
			BuildWidgetFromNode(RootNode)
		];
	}

	TSharedRef<SWidget> SFluxPrimeDockSpace::BuildWidgetFromNode(const TSharedPtr<FFluxPrimeDockNode>& Node)
	{
		if (!Node.IsValid())
		{
			return SNew(SBox);
		}

		if (Node->NodeType == EDockNodeType::LeafWell)
		{
			return SNew(SFluxPrimeDockWell)
				.DockNode(Node)
				.OnCloseTab(OnCloseTabCallback)
				.OnCreatePanel(OnCreatePanelCallback)
				.OnGetPanelTitle(OnGetPanelTitleCallback)
				.OnDockDrop(OnDockDropCallback)
				.OnTabSelectionChanged(OnLayoutChangedCallback);
		}

		TSharedRef<SSplitter> Splitter = SNew(SSplitter)
			.Orientation(Node->SplitOrientation);

		if (Node->FirstChild.IsValid())
		{
			FSimpleDelegate LayoutChanged = OnLayoutChangedCallback;
			Splitter->AddSlot()
				.Value(Node->SplitRatio)
				.OnSlotResized(SSplitter::FOnSlotResized::CreateLambda([Node, LayoutChanged](float NewSize)
				{
					Node->SplitRatio = FMath::Clamp(NewSize, 0.1f, 0.9f);
					LayoutChanged.ExecuteIfBound();
				}))
				[
					BuildWidgetFromNode(Node->FirstChild)
				];
		}

		if (Node->SecondChild.IsValid())
		{
			Splitter->AddSlot()
				.Value(1.0f - Node->SplitRatio)
				[
					BuildWidgetFromNode(Node->SecondChild)
				];
		}

		return Splitter;
	}
}