#pragma once

#include "CoreMinimal.h"
#include "Input/DragAndDrop.h"
#include "Widgets/SCompoundWidget.h"

namespace FluxPrimeWorkbench
{
	class SFluxPrimeDockWell;

	DECLARE_DELEGATE_RetVal_OneParam(FReply, FOnPanelCloseRequested, FName);
	DECLARE_DELEGATE_RetVal_OneParam(FReply, FOnTabDragDetected, FName);

	/**
	 * Internal-only drag-and-drop operation for rearranging tabs inside the Workbench.
	 */
	class FFluxPrimeDockDragDropOp : public FDragDropOperation
	{
	public:
		DRAG_DROP_OPERATOR_TYPE(FFluxPrimeDockDragDropOp, FDragDropOperation)

		static TSharedRef<FFluxPrimeDockDragDropOp> New(
			FName InPanelId,
			const FText& InPanelTitle,
			TWeakPtr<SFluxPrimeDockWell> InSourceWell);

		virtual TSharedPtr<SWidget> GetDefaultDecorator() const override;

		FName PanelId = NAME_None;
		FText PanelTitle;
		TWeakPtr<SFluxPrimeDockWell> SourceWell;
	};

	/**
	 * Tab strip button with text title, close button (when unlocked), and drag detection.
	 */
	class SFluxPrimeTabButton : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFluxPrimeTabButton)
			: _PanelId(NAME_None)
			, _Title(FText::GetEmpty())
			, _bIsActive(false)
			, _bIsLayoutLocked(false)
		{}
		SLATE_ARGUMENT(FName, PanelId)
		SLATE_ARGUMENT(FText, Title)
		SLATE_ARGUMENT(bool, bIsActive)
		SLATE_ARGUMENT(bool, bIsLayoutLocked)
		SLATE_EVENT(FSimpleDelegate, OnActivateTab)
		SLATE_EVENT(FOnPanelCloseRequested, OnCloseTab)
		SLATE_EVENT(FOnTabDragDetected, OnDragDetected)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);

		virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
		virtual FReply OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	private:
		FName PanelId = NAME_None;
		FText Title;
		bool bIsActive = false;
		bool bIsLayoutLocked = false;
		FSimpleDelegate OnActivateTabCallback;
		FOnPanelCloseRequested OnCloseTabCallback;
		FOnTabDragDetected OnDragDetectedCallback;
	};
}