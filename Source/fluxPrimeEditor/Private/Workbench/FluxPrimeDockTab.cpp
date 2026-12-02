#include "Workbench/FluxPrimeDockTab.h"
#include "InputCoreTypes.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace FluxPrimeWorkbench
{
	TSharedRef<FFluxPrimeDockDragDropOp> FFluxPrimeDockDragDropOp::New(
		FName InPanelId,
		const FText& InPanelTitle,
		TWeakPtr<SFluxPrimeDockWell> InSourceWell)
	{
		TSharedRef<FFluxPrimeDockDragDropOp> Op = MakeShared<FFluxPrimeDockDragDropOp>();
		Op->PanelId = InPanelId;
		Op->PanelTitle = InPanelTitle;
		Op->SourceWell = InSourceWell;
		Op->Construct();
		return Op;
	}

	TSharedPtr<SWidget> FFluxPrimeDockDragDropOp::GetDefaultDecorator() const
	{
		return SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Menu.Background"))
			.Padding(FMargin(10.0f, 6.0f))
			[
				SNew(STextBlock)
				.Text(PanelTitle)
			];
	}

	void SFluxPrimeTabButton::Construct(const FArguments& Args)
	{
		PanelId = Args._PanelId;
		Title = Args._Title;
		bIsActive = Args._bIsActive;
		bIsLayoutLocked = Args._bIsLayoutLocked;
		OnActivateTabCallback = Args._OnActivateTab;
		OnCloseTabCallback = Args._OnCloseTab;
		OnDragDetectedCallback = Args._OnDragDetected;

		const FLinearColor TabBgTint = bIsActive
			? FLinearColor(0.22f, 0.22f, 0.22f, 1.0f)
			: FLinearColor(0.08f, 0.08f, 0.08f, 1.0f);

		const FLinearColor TextTint = bIsActive
			? FLinearColor::White
			: FLinearColor(0.65f, 0.65f, 0.65f, 1.0f);

		const FName CapturedPanelId = PanelId;
		const FOnPanelCloseRequested CapturedOnClose = OnCloseTabCallback;

		ChildSlot
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.BorderBackgroundColor(TabBgTint)
			.Padding(FMargin(10.0f, 4.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(Title)
					.ColorAndOpacity(TextTint)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
				[
					SNew(SButton)
					.Visibility(bIsLayoutLocked ? EVisibility::Collapsed : EVisibility::Visible)
					.ButtonStyle(FAppStyle::Get(), "SimpleButton")
					.ContentPadding(FMargin(4.0f, 0.0f))
					.OnClicked_Lambda([CapturedPanelId, CapturedOnClose]()
					{
						if (CapturedOnClose.IsBound())
						{
							return CapturedOnClose.Execute(CapturedPanelId);
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("×")))
						.ColorAndOpacity(TextTint)
					]
				]
			]
		];
	}

	FReply SFluxPrimeTabButton::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
	{
		if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
		{
			if (OnActivateTabCallback.IsBound())
			{
				OnActivateTabCallback.Execute();
			}

			if (!bIsLayoutLocked)
			{
				return FReply::Handled().DetectDrag(SharedThis(this), EKeys::LeftMouseButton);
			}
			return FReply::Handled();
		}
		return FReply::Unhandled();
	}

	FReply SFluxPrimeTabButton::OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
	{
		if (!bIsLayoutLocked && OnDragDetectedCallback.IsBound())
		{
			return OnDragDetectedCallback.Execute(PanelId);
		}
		return FReply::Unhandled();
	}
}