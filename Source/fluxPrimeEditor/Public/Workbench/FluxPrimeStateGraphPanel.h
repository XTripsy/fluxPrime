#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Workbench/FluxPrimeStateGraphModel.h"

class UFluxPrimeStateConfiguration;
class SFluxPrimeGraphCanvas;
class SScrollBox;
class SEditableTextBox;
class STextBlock;
class IStructureDetailsView;
class FSlateWindowElementList;
struct FGeometry;

/**
 * 2D state machine view over UFluxPrimeStateIdentity::StateData.
 *
 * The canvas is painted by this widget; every mutation goes through FFluxPrimeStateGraphModel, so
 * validation and undo behave the same whether the click came from the canvas or the transition list.
 */
class SFluxPrimeStateGraphPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SFluxPrimeStateGraphPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** Selects the asset shown on the canvas. Clears selection and re-runs auto-layout for new nodes. */
	void SetIdentity(UFluxPrimeStateConfiguration* InIdentity, FName InDomainName);

	// Canvas contract, called by SFluxPrimeGraphCanvas.
	void PaintCanvas(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId) const;
	int32 HitTestNode(const FVector2D& GraphPosition) const;
	void OnCanvasMouseDown(const FVector2D& LocalPosition, bool bRightButton);
	void OnCanvasMouseMove(const FVector2D& LocalPosition);
	void OnCanvasMouseUp();
	void OnCanvasMouseWheel(const FVector2D& LocalPosition, float Delta);
	bool IsDraggingNode() const { return bDraggingNode; }

private:
	void Refresh();
	void RebuildTransitionList();
	void RefreshInspector();
	void ResolvePositions();
	void AutoArrange();
	void SavePositions();
	void SetStatus(const FString& Message);
	void SelectStateAt(int32 StateIndex);
	FString ValidateCurrentGraph() const;

	TSharedRef<SWidget> MakeStateTypeMenu();
	TSharedRef<SWidget> MakeTargetStateMenu();
	TSharedRef<SWidget> MakeConditionMenu();
	bool HasSelectedState() const { return SelectedState != INDEX_NONE; }
	bool HasSelectedFragment() const { return SelectedFragment != INDEX_NONE; }

	FVector2D GraphToLocal(const FVector2D& GraphPosition) const;
	FVector2D LocalToGraph(const FVector2D& LocalPosition) const;
	FString NodeTitle(int32 StateIndex) const;
	FString NodeSubtitle(int32 StateIndex) const;

	void AddStateOfType(const UScriptStruct* StateType);
	void AddTransitionTo(const FGameplayTag& TargetTag);
	void RetypeSelected(const UScriptStruct* ConditionType);
	void DeleteSelection();
	void MoveSelected(int32 Offset);

	TUniquePtr<FFluxPrimeStateGraphModel> Model;

	TSharedPtr<SFluxPrimeGraphCanvas> Canvas;
	TSharedPtr<SScrollBox> TransitionList;
	TSharedPtr<IStructureDetailsView> Inspector;
	TSharedPtr<SEditableTextBox> TagInput;
	TSharedPtr<STextBlock> StatusText;

	TMap<FGameplayTag, FVector2D> Positions;
	FVector2D Pan = FVector2D(60.0, 60.0);
	float Zoom = 1.0f;

	int32 SelectedState = INDEX_NONE;
	int32 SelectedFragment = INDEX_NONE;

	bool bDraggingNode = false;
	bool bDraggingPan = false;
	FVector2D DragOffset = FVector2D::ZeroVector;
	FVector2D LastMouseLocal = FVector2D::ZeroVector;

	bool bDirty = true;
	int32 LastStateCount = 0;
};
