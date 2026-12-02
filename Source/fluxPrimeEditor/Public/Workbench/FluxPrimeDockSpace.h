#pragma once

#include "CoreMinimal.h"
#include "Workbench/FluxPrimeDockLayout.h"
#include "Workbench/FluxPrimeDockTab.h"
#include "Widgets/SCompoundWidget.h"

class SBorder;
class SBox;
class SHorizontalBox;

namespace FluxPrimeWorkbench
{
	class SFluxPrimeDockWell;

	DECLARE_DELEGATE_RetVal_OneParam(TSharedRef<SWidget>, FOnCreatePanel, FName);
	DECLARE_DELEGATE_RetVal_OneParam(FText, FOnGetPanelTitle, FName);
	DECLARE_DELEGATE_RetVal_ThreeParams(FReply, FOnDockDrop, TSharedPtr<SFluxPrimeDockWell>, EDockDropZone, TSharedPtr<FFluxPrimeDockDragDropOp>);

	/**
	 * Leaf dock container holding a tab strip, active panel content, and 5-zone drop preview overlay.
	 */
	class SFluxPrimeDockWell : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFluxPrimeDockWell) {}
			SLATE_ARGUMENT(TSharedPtr<FFluxPrimeDockNode>, DockNode)
			SLATE_EVENT(FOnPanelCloseRequested, OnCloseTab)
			SLATE_EVENT(FOnCreatePanel, OnCreatePanel)
			SLATE_EVENT(FOnGetPanelTitle, OnGetPanelTitle)
			SLATE_EVENT(FOnDockDrop, OnDockDrop)
			SLATE_EVENT(FSimpleDelegate, OnTabSelectionChanged)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args);
		void RebuildTabStrip();
		void UpdateActiveContent();

		virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
		virtual void OnDragLeave(const FDragDropEvent& DragDropEvent) override;
		virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;

		TSharedPtr<FFluxPrimeDockNode> GetDockNode() const { return DockNode; }

	private:
		TSharedRef<SWidget> MakeTabButton(FName PanelId, const FText& Title, bool bIsActive);
		FReply OnTabDragDetected(FName PanelId);

		static EDockDropZone ComputeDropZone(const FVector2D& LocalPos, const FVector2D& Size);
		void UpdateDropPreview(const FGeometry& MyGeometry);
		static bool IsLayoutLocked();

		TSharedPtr<FFluxPrimeDockNode> DockNode;
		TSharedPtr<SHorizontalBox> TabStripBox;
		TSharedPtr<SBox> ContentBox;
		TSharedPtr<SBorder> DropPreviewBorder;

		FOnPanelCloseRequested OnCloseTabCallback;
		FOnCreatePanel OnCreatePanelCallback;
		FOnGetPanelTitle OnGetPanelTitleCallback;
		FOnDockDrop OnDockDropCallback;
		FSimpleDelegate OnTabSelectionChangedCallback;

		EDockDropZone DropZonePreview = EDockDropZone::None;
	};

	/**
	 * Root embedded Slate dock space building nested SSplitter and SFluxPrimeDockWell widgets.
	 */
	class SFluxPrimeDockSpace : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFluxPrimeDockSpace) {}
			SLATE_ARGUMENT(TSharedPtr<FFluxPrimeDockNode>, RootNode)
			SLATE_EVENT(FOnPanelCloseRequested, OnCloseTab)
			SLATE_EVENT(FOnCreatePanel, OnCreatePanel)
			SLATE_EVENT(FOnGetPanelTitle, OnGetPanelTitle)
			SLATE_EVENT(FOnDockDrop, OnDockDrop)
			SLATE_EVENT(FSimpleDelegate, OnLayoutChanged)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args);
		void SetRootNode(const TSharedPtr<FFluxPrimeDockNode>& InRootNode);
		void RebuildDockTree();

	private:
		TSharedRef<SWidget> BuildWidgetFromNode(const TSharedPtr<FFluxPrimeDockNode>& Node);

		TSharedPtr<FFluxPrimeDockNode> RootNode;
		FOnPanelCloseRequested OnCloseTabCallback;
		FOnCreatePanel OnCreatePanelCallback;
		FOnGetPanelTitle OnGetPanelTitleCallback;
		FOnDockDrop OnDockDropCallback;
		FSimpleDelegate OnLayoutChangedCallback;
	};
}