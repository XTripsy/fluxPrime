#pragma once

#include "CoreMinimal.h"
#include "EditorUndoClient.h"
#include "Validation/FluxPrimeValidationService.h"
#include "Workbench/FluxPrimeDockLayout.h"
#include "Workbench/FluxPrimeDockSpace.h"
#include "Workbench/FluxPrimeOrderingService.h"
#include "Widgets/SCompoundWidget.h"

class IDetailsView;
class SDockTab;
class SFluxPrimeStateGraphPanel;
class SScrollBox;
class STextBlock;
class UFluxPrimeAnimationData;
class UFluxPrimeBaseEntityConfiguration;
enum class EFluxPrimeConfigSlot : uint8;
struct FFluxPrimeWorkbenchSession;

namespace FluxPrimeWorkbench
{
	/**
	 * Main FluxPrime Workbench widget hosting session-scoped drag-and-drop panels,
	 * contextual Details/VAT views, visual State Machine Graph, and ordering/validation tools.
	 */
	class SWorkbench : public SCompoundWidget, public FEditorUndoClient
	{
	public:
		SLATE_BEGIN_ARGS(SWorkbench) {}
			SLATE_ARGUMENT(TSharedPtr<SDockTab>, OwnerTab)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args);
		virtual ~SWorkbench() override;

		// FEditorUndoClient
		virtual void PostUndo(bool bSuccess) override { bStale = true; }
		virtual void PostRedo(bool bSuccess) override { bStale = true; }

		// SWidget
		virtual void Tick(const FGeometry& Geometry, double Time, float Delta) override;

		// Dock management
		void ClosePanel(FName PanelId);
		void AddPanel(FName PanelId);
		void ResetLayout();
		void ToggleLayoutLock();
		FReply HandleDockDrop(
			TSharedPtr<SFluxPrimeDockWell> TargetWell,
			EDockDropZone DropZone,
			TSharedPtr<FFluxPrimeDockDragDropOp> DragOp);

		// Panel builders (invoked by Panels::MakePanel)
		TSharedRef<SWidget> MakeConfigsPanel();
		TSharedRef<SWidget> MakeArchetypesPanel();
		TSharedRef<SWidget> MakeDetailsPanel();
		TSharedRef<SWidget> MakeInspectorPanel();
		TSharedRef<SWidget> MakeGraphPanel();
		TSharedRef<SWidget> MakeDiagnosticsPanel();

	private:
		static bool IsPIE();
		static bool IsLayoutLocked();

		void RebuildDockSpace();
		FFluxPrimeDockNodePtr LoadOrCreateDefaultLayout();
		FFluxPrimeDockNodePtr CreateDefaultLayout();
		void SaveLayout();

		void FillConfigs();
		void FillCatalog();
		void FillDiagnostics();
		void Refresh();

		void InspectAsset(UObject* Asset);
		void SelectIdentity(UFluxPrimeBaseEntityConfiguration* Identity);

		void PreviewSystems();
		void ApplySystems();
		void MoveCatalog(int32 FromIndex, int32 ToIndex);

		TSharedRef<SWidget> MakeDropZone(bool bConfigs, TSharedRef<SWidget> Content);
		FFluxPrimeResolvedProfile ResolveContext() const;
		void AddConfigSlot(TSharedPtr<SScrollBox> Into, const TCHAR* Label, EFluxPrimeConfigSlot Slot);
		static bool AcceptsClass(const UClass* Class, bool bConfigs);
		bool IsSessionRelevant(const UObject* Object) const;
		void RefreshSessionDetails();
		TSharedRef<SWidget> MakePanelsMenu();

		// Session & state
		TSharedPtr<FFluxPrimeWorkbenchSession> Session;
		TWeakPtr<SDockTab> OwnerTab;
		TWeakObjectPtr<UFluxPrimeAnimationData> ActiveAnimationData;
		FDelegateHandle ChangedHandle;
		bool bStale = false;
		double LastRefresh = 0.0;
		FFluxPrimeOrderPreview SystemPreview;

		// Dock layout
		FFluxPrimeDockNodePtr RootDockNode;
		TSharedPtr<SFluxPrimeDockSpace> DockSpace;

		// Panel widgets
		TSharedPtr<SScrollBox> Configs;
		TSharedPtr<SScrollBox> Catalog;
		TSharedPtr<SScrollBox> Diagnostics;
		TSharedPtr<STextBlock> Status;
		TSharedPtr<IDetailsView> AssetDetails;
		TSharedPtr<IDetailsView> Details;
		TSharedPtr<IDetailsView> VATDetails;
		TSharedPtr<SFluxPrimeStateGraphPanel> GraphPanel;
	};
}