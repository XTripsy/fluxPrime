// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EditorUndoClient.h"
#include "GameplayTagContainer.h"
#include "Misc/NotifyHook.h"
#include "Widgets/SCompoundWidget.h"
#include "Workbench/FluxPrimeStateGraphGeometry.h"
#include "Workbench/FluxPrimeStateGraphModel.h"

class UFluxPrimeStateConfiguration;
class SFluxPrimeGraphCanvas;
class SGameplayTagCombo;
class SScrollBox;
class STextBlock;
class IStructureDetailsView;
class FSlateWindowElementList;
struct FFluxPrimeWorkbenchSession;
struct FGeometry;

/**
 * 2D state machine view over UFluxPrimeStateConfiguration::StateData.
 *
 * The canvas is painted by this widget; every structural mutation goes through FFluxPrimeStateGraphModel,
 * while property edits inside Inspector flow through FNotifyHook so Undo/Redo, Modify(), dirty marking,
 * and schema-aware FFluxPrimeDataConfig bindings behave consistently with Workbench details views.
 */
class FLUXPRIMEEDITOR_API SFluxPrimeStateGraphPanel
	: public SCompoundWidget
	, public FEditorUndoClient
	, public FNotifyHook
{
public:
	SLATE_BEGIN_ARGS(SFluxPrimeStateGraphPanel) {}
		SLATE_ARGUMENT(TWeakPtr<FFluxPrimeWorkbenchSession>, Session)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SFluxPrimeStateGraphPanel() override;
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	// FEditorUndoClient
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override;

	// FNotifyHook
	virtual void NotifyPreChange(FProperty* PropertyAboutToChange) override;
	virtual void NotifyPreChange(FEditPropertyChain* PropertyAboutToChange) override;
	virtual void NotifyPostChange(const FPropertyChangedEvent& PropertyChangedEvent, FProperty* PropertyThatChanged) override;
	virtual void NotifyPostChange(const FPropertyChangedEvent& PropertyChangedEvent, FEditPropertyChain* PropertyThatChanged) override;

	/**
	 * Selects the asset shown on the canvas.
	 * Preserves selection and pan/zoom when re-selecting the exact same (Identity, DomainName),
	 * refreshing bindings safely instead of wiping active edge/state focus.
	 */
	void SetIdentity(UFluxPrimeStateConfiguration* InIdentity, FName InDomainName);

	/** Forces the nested Inspector view to re-evaluate schema/customization rows (e.g. after session DataStore change). */
	void ForceRefreshInspector();

	// Canvas contract, called by SFluxPrimeGraphCanvas.
	void PaintCanvas(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId) const;
	int32 HitTestNode(const FVector2D& GraphPosition) const;
	FFluxPrimeGraphEdgeId HitTestEdge(const FVector2D& LocalPosition) const;
	void OnCanvasMouseDown(const FVector2D& LocalPosition, bool bRightButton);
	void OnCanvasMouseMove(const FVector2D& LocalPosition);
	void OnCanvasMouseUp();
	void OnCanvasMouseLeave();
	void OnCanvasMouseWheel(const FVector2D& LocalPosition, float Delta);
	bool IsDraggingNode() const { return bDraggingNode; }
	bool IsHoveringEdge() const { return HoveredEdge.IsValid(); }
	FText GetCanvasToolTipText() const;

	// Selection & inspection helpers (also used by headless automation tests).
	void SelectStateAt(int32 StateIndex);
	void SelectEdge(FFluxPrimeGraphEdgeId Edge);
	void ClearSelection();
	void ValidateSelection();
	FString ValidateCurrentGraph() const;

	int32 GetSelectedStateIndex() const { return SelectedState; }
	int32 GetSelectedFragmentIndex() const { return SelectedFragment; }
	FFluxPrimeGraphEdgeId GetHoveredEdge() const { return HoveredEdge; }
	int32 GetHoveredNodeIndex() const { return HoveredNode; }
	TSharedPtr<IStructureDetailsView> GetInspector() const { return Inspector; }
	const UScriptStruct* GetInspectedScriptStruct() const;
	FNotifyHook* GetInspectorNotifyHook() { return this; }
	void SetSelectedNewStateTag(const FGameplayTag& InTag) { SelectedNewStateTag = InTag; }
	FGameplayTag GetSelectedNewStateTag() const { return SelectedNewStateTag; }

private:
	static bool IsPIE();

	void Refresh(bool bForceRebindInspector = false);
	void RebuildTransitionList();
	void RefreshInspector(bool bForceRebind = false);
	void RebuildCanvasGeometry() const;
	void ResolvePositions();
	void AutoArrange();
	void SavePositions();
	void MigrateNodePositionTag(const FGameplayTag& OldTag, const FGameplayTag& NewTag);
	void SetStatus(const FString& Message);
	uint32 ComputeGraphSignature() const;

	void HandleInspectorPreChange();
	void HandleInspectorPostChange(const FPropertyChangedEvent& PropertyChangedEvent);
	void OnInspectorFinishedChangingProperties(const FPropertyChangedEvent& PropertyChangedEvent);
	void EndFallbackTransactionIfActive();

	TSharedRef<SWidget> MakeStateTypeMenu();
	TSharedRef<SWidget> MakeTargetStateMenu();
	TSharedRef<SWidget> MakeConditionMenu();

	bool CanEditGraph() const;
	bool HasSelectedState() const { return CanEditGraph() && SelectedState != INDEX_NONE; }
	bool HasSelectedFragment() const { return CanEditGraph() && SelectedState != INDEX_NONE && SelectedFragment != INDEX_NONE; }
	bool HasAnyStates() const { return Model && Model->NumStates() > 0; }

	EVisibility GetTransitionHeaderVisibility() const;
	EVisibility GetEmptyFragmentNoticeVisibility() const;
	FText GetTransitionHeaderText() const;

	FVector2D GraphToLocal(const FVector2D& GraphPosition) const;
	FVector2D LocalToGraph(const FVector2D& LocalPosition) const;
	FString NodeTitle(int32 StateIndex) const;
	FString NodeSubtitle(int32 StateIndex) const;

	void AddStateOfType(const UScriptStruct* StateType);
	void AddTransitionTo(const FGameplayTag& TargetTag);
	void RetypeSelected(const UScriptStruct* ConditionType);
	void DeleteSelection();
	void MoveSelected(int32 Offset);

	TWeakPtr<FFluxPrimeWorkbenchSession> WeakSession;
	TUniquePtr<FFluxPrimeStateGraphModel> Model;

	TSharedPtr<SFluxPrimeGraphCanvas> Canvas;
	TSharedPtr<SScrollBox> TransitionList;
	TSharedPtr<IStructureDetailsView> Inspector;
	TSharedPtr<SGameplayTagCombo> TagPicker;
	TSharedPtr<STextBlock> StatusText;

	FGameplayTag SelectedNewStateTag;
	TMap<FGameplayTag, FVector2D> Positions;
	mutable TArray<FFluxPrimeGraphNodeRect> CachedNodes;
	mutable TArray<FFluxPrimeGraphEdgeGeometry> CachedEdges;
	mutable bool bGeometryDirty = true;

	FVector2D Pan = FVector2D(60.0, 60.0);
	float Zoom = 1.0f;

	int32 SelectedState = INDEX_NONE;
	int32 SelectedFragment = INDEX_NONE;
	int32 HoveredNode = INDEX_NONE;
	FFluxPrimeGraphEdgeId HoveredEdge;

	bool bDraggingNode = false;
	bool bDraggingPan = false;
	FVector2D DragOffset = FVector2D::ZeroVector;
	FVector2D LastMouseLocal = FVector2D::ZeroVector;

	bool bDirty = true;
	int32 LastStateCount = 0;
	uint32 LastGraphSignature = 0;

	int32 PreEditStateIndex = INDEX_NONE;
	FGameplayTag PreEditIdentityStateTag;
	int32 ActiveFallbackTransactionIndex = INDEX_NONE;
	bool bBroadcastingPropertyChange = false;

	const UScriptStruct* LastBoundStructType = nullptr;
	const void* LastBoundStructMemory = nullptr;
};
