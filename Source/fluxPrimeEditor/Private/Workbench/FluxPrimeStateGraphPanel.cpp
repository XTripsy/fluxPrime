#include "Workbench/FluxPrimeStateGraphPanel.h"

#include "Editor.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "IStructureDetailsView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Rendering/DrawElements.h"
#include "Settings/FluxPrimeWorkbenchUserSettings.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "UObject/StructOnScope.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FluxPrimeStateGraphPanel"

namespace
{
/** Node size in graph units; zoom scales it at paint time. */
constexpr float NodeWidth = 170.0f;
constexpr float NodeHeight = 58.0f;
constexpr float ColumnSpacing = 230.0f;
constexpr float RowSpacing = 150.0f;

const FLinearColor EdgeColor(0.55f, 0.60f, 0.70f, 1.0f);
const FLinearColor NodeColor(0.13f, 0.14f, 0.16f, 1.0f);
const FLinearColor SelectedColor(0.10f, 0.42f, 0.80f, 1.0f);
const FLinearColor NodeText(0.92f, 0.93f, 0.95f, 1.0f);
const FLinearColor SubtleText(0.62f, 0.64f, 0.68f, 1.0f);

FString ShortTag(const FGameplayTag& Tag)
{
	const FString Full = Tag.ToString();
	int32 Index = INDEX_NONE;
	if (Full.FindLastChar(TEXT('.'), Index)) return Full.Mid(Index + 1);
	return Full;
}

const UScriptStruct* FirstConditionForDomain(const FName DomainName)
{
	const TArray<UScriptStruct*> Conditions =
		FFluxPrimeStateMachineRegistry::Get().GetRegisteredTransitionStructs(DomainName);
	return Conditions.IsEmpty() ? nullptr : Conditions[0];
}
}

/** Paints edges and owns canvas input: pan, zoom, and node drags. */
class SFluxPrimeGraphCanvas : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SFluxPrimeGraphCanvas) {}
		SLATE_ARGUMENT(TWeakPtr<SFluxPrimeStateGraphPanel>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		SetCanTick(false);
		Owner = InArgs._Owner;
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override
	{
		const int32 OwnLayer = SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId,
			InWidgetStyle, bParentEnabled);
		if (const TSharedPtr<SFluxPrimeStateGraphPanel> Pinned = Owner.Pin())
		{
			Pinned->PaintCanvas(AllottedGeometry, OutDrawElements, OwnLayer + 1);
			return OwnLayer + 2;
		}
		return OwnLayer;
	}

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		const TSharedPtr<SFluxPrimeStateGraphPanel> Pinned = Owner.Pin();
		if (!Pinned) return FReply::Unhandled();

		const bool bRight = MouseEvent.GetEffectingButton() == EKeys::RightMouseButton;
		if (!bRight && MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();

		Pinned->OnCanvasMouseDown(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()), bRight);
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}

	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (const TSharedPtr<SFluxPrimeStateGraphPanel> Pinned = Owner.Pin())
		{
			Pinned->OnCanvasMouseMove(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
			return FReply::Handled();
		}
		return FReply::Unhandled();
	}

	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (const TSharedPtr<SFluxPrimeStateGraphPanel> Pinned = Owner.Pin())
		{
			Pinned->OnCanvasMouseUp();
		}
		return FReply::Handled().ReleaseMouseCapture();
	}

	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (const TSharedPtr<SFluxPrimeStateGraphPanel> Pinned = Owner.Pin())
		{
			Pinned->OnCanvasMouseWheel(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()),
				MouseEvent.GetWheelDelta());
			return FReply::Handled();
		}
		return FReply::Unhandled();
	}

	virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override
	{
		const TSharedPtr<SFluxPrimeStateGraphPanel> Pinned = Owner.Pin();
		if (Pinned && Pinned->IsDraggingNode()) return FCursorReply::Cursor(EMouseCursor::CardinalCross);
		return FCursorReply::Cursor(EMouseCursor::Default);
	}

private:
	TWeakPtr<SFluxPrimeStateGraphPanel> Owner;
};

void SFluxPrimeStateGraphPanel::Construct(const FArguments& InArgs)
{
	const TArray<FFluxPrimeDomainDescriptor>& Domains = FFluxPrimeStateMachineRegistry::Get().GetDomains();
	const FName DefaultDomain = Domains.IsEmpty() ? NAME_None : Domains[0].Domain;
	Model = MakeUnique<FFluxPrimeStateGraphModel>(nullptr, DefaultDomain);

	FDetailsViewArgs DetailsArgs;
	DetailsArgs.bAllowSearch = false;
	DetailsArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	FStructureDetailsViewArgs StructureArgs;
	StructureArgs.bShowObjects = true;
	StructureArgs.bShowAssets = true;
	StructureArgs.bShowClasses = true;
	StructureArgs.bShowInterfaces = false;

	Inspector = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
		.CreateStructureDetailView(DetailsArgs, StructureArgs, nullptr);

	const TWeakPtr<SFluxPrimeStateGraphPanel> WeakSelf =
		TWeakPtr<SFluxPrimeStateGraphPanel>(StaticCastSharedRef<SFluxPrimeStateGraphPanel>(AsShared()));

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2.0f, 0.0f)
			[SNew(STextBlock).Text(LOCTEXT("StateTag", "State tag"))]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SAssignNew(TagInput, SEditableTextBox)
				.HintText(LOCTEXT("StateTagHint", "fluxPrime.States.Idle"))
				.MinDesiredWidth(190.0f)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SComboButton)
				.ButtonContent()[SNew(STextBlock).Text(LOCTEXT("AddState", "+ Add State"))]
				.OnGetMenuContent(this, &SFluxPrimeStateGraphPanel::MakeStateTypeMenu)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SComboButton)
				.ButtonContent()[SNew(STextBlock).Text(LOCTEXT("AddTransition", "+ Add Transition"))]
				.OnGetMenuContent(this, &SFluxPrimeStateGraphPanel::MakeTargetStateMenu)
				.IsEnabled(this, &SFluxPrimeStateGraphPanel::HasSelectedState)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SComboButton)
				.ButtonContent()[SNew(STextBlock).Text(LOCTEXT("Condition", "Condition"))]
				.OnGetMenuContent(this, &SFluxPrimeStateGraphPanel::MakeConditionMenu)
				.IsEnabled(this, &SFluxPrimeStateGraphPanel::HasSelectedFragment)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton).Text(LOCTEXT("MoveUp", "Up"))
				.IsEnabled(this, &SFluxPrimeStateGraphPanel::HasSelectedFragment)
				.OnClicked_Lambda([this] { MoveSelected(-1); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton).Text(LOCTEXT("MoveDown", "Down"))
				.IsEnabled(this, &SFluxPrimeStateGraphPanel::HasSelectedFragment)
				.OnClicked_Lambda([this] { MoveSelected(1); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton).Text(LOCTEXT("Delete", "Delete"))
				.IsEnabled_Lambda([this] { return SelectedState != INDEX_NONE; })
				.OnClicked_Lambda([this] { DeleteSelection(); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton).Text(LOCTEXT("AutoArrange", "Auto-Arrange"))
				.OnClicked_Lambda([this] { AutoArrange(); return FReply::Handled(); })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(4.0f, 2.0f)
		[SAssignNew(StatusText, STextBlock).AutoWrapText(true)]
		+ SVerticalBox::Slot().FillHeight(1.0f)
		[
			SNew(SSplitter)
			.Orientation(Orient_Vertical)
			+ SSplitter::Slot().Value(0.66f)
			[
				SAssignNew(Canvas, SFluxPrimeGraphCanvas)
				.Owner(WeakSelf)
				.Clipping(EWidgetClipping::ClipToBounds)
			]
			+ SSplitter::Slot().Value(0.34f)
			[
				SNew(SSplitter)
				.Orientation(Orient_Horizontal)
				+ SSplitter::Slot().Value(0.42f)
				[SAssignNew(TransitionList, SScrollBox)]
				+ SSplitter::Slot().Value(0.58f)
				[Inspector->GetWidget().ToSharedRef()]
			]
		]
	];

	Refresh();
}

void SFluxPrimeStateGraphPanel::SetIdentity(UFluxPrimeStateConfiguration* InIdentity, FName InDomainName)
{
	FName EffectiveDomain = InDomainName;
	if (EffectiveDomain.IsNone())
	{
		const TArray<FFluxPrimeDomainDescriptor>& Domains = FFluxPrimeStateMachineRegistry::Get().GetDomains();
		EffectiveDomain = Domains.IsEmpty() ? NAME_None : Domains[0].Domain;
	}
	Model = MakeUnique<FFluxPrimeStateGraphModel>(InIdentity, EffectiveDomain);
	SelectedState = INDEX_NONE;
	SelectedFragment = INDEX_NONE;
	Positions.Reset();
	bDirty = true;
	Refresh();
}

void SFluxPrimeStateGraphPanel::Refresh()
{
	if (!Model) return;

	Model->SetReadOnly(GEditor && GEditor->PlayWorld != nullptr);
	ResolvePositions();

	LastStateCount = Model->NumStates();
	bDirty = true;

	if (SelectedState >= Model->NumStates()) SelectedState = INDEX_NONE;
	if (SelectedState != INDEX_NONE)
	{
		const int32 NumFragments = Model->NumTransitions(SelectedState);
		if (SelectedFragment >= NumFragments) SelectedFragment = INDEX_NONE;
	}

	RebuildTransitionList();
	RefreshInspector();

	const FString Validation = ValidateCurrentGraph();
	SetStatus(Validation.IsEmpty()
		? FString::Printf(TEXT("%d states. Left-drag nodes, right-drag to pan, wheel to zoom."), Model->NumStates())
		: Validation);
}

void SFluxPrimeStateGraphPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	if (!Model) return;

	// PIE can start while the tab is open; pick the guard up without a rebuild.
	const bool bWantsReadOnly = GEditor && GEditor->PlayWorld != nullptr;
	if (bWantsReadOnly) Model->SetReadOnly(true);

	if (Model->NumStates() != LastStateCount)
	{
		if (Model->NumStates() > LastStateCount) AutoArrange();
		Refresh();
	}

	if (bDirty)
	{
		bDirty = false;
		Canvas->Invalidate(EInvalidateWidgetReason::Paint);
	}
}

void SFluxPrimeStateGraphPanel::ResolvePositions()
{
	Positions.Reset();
	if (!Model || !Model->GetIdentity()) return;

	const UFluxPrimeWorkbenchUserSettings* Settings = GetDefault<UFluxPrimeWorkbenchUserSettings>();

	for (int32 Index = 0; Index < Model->NumStates(); ++Index)
	{
		const FFluxPrimeStateDataEditor* State = Model->GetState(Index);
		if (!State) continue;

		const FString Key = UFluxPrimeWorkbenchUserSettings::MakeNodePositionKey(Model->GetIdentity(), State->IdentityState);
		if (const FVector2D* Stored = Settings->FindStateNodePosition(Key))
		{
			Positions.Add(State->IdentityState, *Stored);
			continue;
		}

		const int32 Columns = FMath::Max(1, FMath::CeilToInt(FMath::Sqrt(static_cast<double>(Model->NumStates()))));
		const FVector2D Generated(static_cast<float>(Index % Columns) * ColumnSpacing,
			static_cast<float>(Index / Columns) * RowSpacing);
		Positions.Add(State->IdentityState, Generated);
	}
}

void SFluxPrimeStateGraphPanel::AutoArrange()
{
	if (!Model || !Model->GetIdentity()) return;

	const int32 Columns = FMath::Max(1, FMath::CeilToInt(FMath::Sqrt(static_cast<double>(FMath::Max(1, Model->NumStates())))));
	for (int32 Index = 0; Index < Model->NumStates(); ++Index)
	{
		const FFluxPrimeStateDataEditor* State = Model->GetState(Index);
		if (!State) continue;
		Positions.Add(State->IdentityState, FVector2D(static_cast<float>(Index % Columns) * ColumnSpacing,
			static_cast<float>(Index / Columns) * RowSpacing));
	}

	SavePositions();
	Pan = FVector2D(60.0, 60.0);
	Zoom = 1.0f;
	bDirty = true;
}

void SFluxPrimeStateGraphPanel::SavePositions()
{
	if (!Model || !Model->GetIdentity()) return;

	UFluxPrimeWorkbenchUserSettings* Settings = GetMutableDefault<UFluxPrimeWorkbenchUserSettings>();
	for (const TPair<FGameplayTag, FVector2D>& Pair : Positions)
	{
		Settings->SetStateNodePosition(
			UFluxPrimeWorkbenchUserSettings::MakeNodePositionKey(Model->GetIdentity(), Pair.Key), Pair.Value);
	}
	Settings->SaveConfig();
}

FString SFluxPrimeStateGraphPanel::ValidateCurrentGraph() const
{
	if (!Model || !Model->GetIdentity()) return TEXT("Drop a State Identity into the session to author states.");

	TArray<FString> Problems;
	TSet<FGameplayTag> Seen;

	for (int32 Index = 0; Index < Model->NumStates(); ++Index)
	{
		const FFluxPrimeStateDataEditor* State = Model->GetState(Index);
		if (!State) continue;

		if (Seen.Contains(State->IdentityState))
		{
			Problems.Add(FString::Printf(TEXT("Duplicate state tag '%s' blocks runtime init."),
				*State->IdentityState.ToString()));
		}
		Seen.Add(State->IdentityState);

		if (!FFluxPrimeStateGraphModel::IsStateTypeSupported(Model->GetDomainName(), State->State.GetScriptStruct()))
		{
			Problems.Add(FString::Printf(TEXT("State '%s' uses an unregistered state struct; it will not execute."),
				*State->IdentityState.ToString()));
		}

		const FFluxPrimeBaseStateTransition* Wrapper = Model->GetTransitionWrapper(Index);
		if (!Wrapper) continue;

		for (const FFluxPrimeTransitionFragment& Fragment : Wrapper->GetTransitionFragments())
		{
			if (!FFluxPrimeStateGraphModel::IsConditionTypeSupported(Model->GetDomainName(), Fragment.TransitionFragment.GetScriptStruct()))
			{
				Problems.Add(FString::Printf(TEXT("Transition '%s -> %s' uses an unregistered condition."),
					*Fragment.FromStateTag.ToString(), *Fragment.ToStateTag.ToString()));
			}
			if (Fragment.FromStateTag != State->IdentityState)
			{
				Problems.Add(FString::Printf(TEXT("Transition stored under '%s' starts at '%s'; it only fires after a chained arrow."),
					*State->IdentityState.ToString(), *Fragment.FromStateTag.ToString()));
			}
		}
	}

	return FString::Join(Problems, TEXT("\n"));
}

void SFluxPrimeStateGraphPanel::SetStatus(const FString& Message)
{
	if (StatusText.IsValid()) StatusText->SetText(FText::FromString(Message));
}

FVector2D SFluxPrimeStateGraphPanel::GraphToLocal(const FVector2D& GraphPosition) const
{
	return GraphPosition * Zoom + Pan;
}

FVector2D SFluxPrimeStateGraphPanel::LocalToGraph(const FVector2D& LocalPosition) const
{
	return (LocalPosition - Pan) / Zoom;
}

int32 SFluxPrimeStateGraphPanel::HitTestNode(const FVector2D& GraphPosition) const
{
	if (!Model) return INDEX_NONE;
	for (int32 Index = Model->NumStates() - 1; Index >= 0; --Index)
	{
		const FFluxPrimeStateDataEditor* State = Model->GetState(Index);
		if (!State) continue;
		const FVector2D* Position = Positions.Find(State->IdentityState);
		if (!Position) continue;

		const FBox2D Bounds(*Position, *Position + FVector2D(NodeWidth, NodeHeight));
		if (Bounds.IsInside(GraphPosition)) return Index;
	}
	return INDEX_NONE;
}

void SFluxPrimeStateGraphPanel::SelectStateAt(int32 StateIndex)
{
	SelectedState = StateIndex;
	SelectedFragment = INDEX_NONE;
	RebuildTransitionList();
	RefreshInspector();
	bDirty = true;
}

void SFluxPrimeStateGraphPanel::OnCanvasMouseDown(const FVector2D& LocalPosition, bool bRightButton)
{
	LastMouseLocal = LocalPosition;
	if (!Model || !Model->GetIdentity()) return;

	if (bRightButton)
	{
		bDraggingPan = true;
		return;
	}

	const int32 Hit = HitTestNode(LocalToGraph(LocalPosition));
	if (Hit == INDEX_NONE)
	{
		SelectStateAt(INDEX_NONE);
		return;
	}

	SelectStateAt(Hit);
	if (const FFluxPrimeStateDataEditor* State = Model->GetState(Hit))
	{
		if (const FVector2D* Position = Positions.Find(State->IdentityState))
		{
			bDraggingNode = true;
			DragOffset = LocalToGraph(LocalPosition) - *Position;
		}
	}
}

void SFluxPrimeStateGraphPanel::OnCanvasMouseMove(const FVector2D& LocalPosition)
{
	if (bDraggingPan)
	{
		Pan += LocalPosition - LastMouseLocal;
		LastMouseLocal = LocalPosition;
		bDirty = true;
		return;
	}

	if (!bDraggingNode || !Model || SelectedState == INDEX_NONE) return;

	const FFluxPrimeStateDataEditor* State = Model->GetState(SelectedState);
	if (!State) return;

	Positions.Add(State->IdentityState, LocalToGraph(LocalPosition) - DragOffset);
	bDirty = true;
}

void SFluxPrimeStateGraphPanel::OnCanvasMouseUp()
{
	if (bDraggingNode) SavePositions();
	bDraggingNode = false;
	bDraggingPan = false;
}

void SFluxPrimeStateGraphPanel::OnCanvasMouseWheel(const FVector2D& LocalPosition, float Delta)
{
	const FVector2D Anchored = LocalToGraph(LocalPosition);
	Zoom = FMath::Clamp(Zoom * (Delta > 0.0f ? 1.1f : 1.0f / 1.1f), 0.3f, 2.5f);
	Pan = LocalPosition - Anchored * Zoom;
	bDirty = true;
}

void SFluxPrimeStateGraphPanel::PaintCanvas(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements,
	int32 LayerId) const
{
	if (!Model || !Model->GetIdentity()) return;

	const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Regular", 9);
	const FSlateBrush* White = FAppStyle::GetBrush(TEXT("WhiteBrush"));
	if (!White) return;

	const FPaintGeometry FullWidget = Geometry.ToPaintGeometry();

	// Edges first, so nodes paint over them.
	for (int32 StateIndex = 0; StateIndex < Model->NumStates(); ++StateIndex)
	{
		const FFluxPrimeStateDataEditor* State = Model->GetState(StateIndex);
		const FFluxPrimeBaseStateTransition* Wrapper = Model->GetTransitionWrapper(StateIndex);
		if (!State || !Wrapper) continue;

		const FVector2D* SourcePosition = Positions.Find(State->IdentityState);
		if (!SourcePosition) continue;

		const TArray<FFluxPrimeTransitionFragment>& Fragments = Wrapper->GetTransitionFragments();
		for (int32 FragmentIndex = 0; FragmentIndex < Fragments.Num(); ++FragmentIndex)
		{
			const FFluxPrimeTransitionFragment& Fragment = Fragments[FragmentIndex];
			const FVector2D* TargetPosition = Positions.Find(Fragment.ToStateTag);
			if (!TargetPosition) continue;

			FVector2D Start;
			FVector2D End;
			FVector2D Control1;
			FVector2D Control2;

			if (Fragment.ToStateTag == State->IdentityState)
			{
				Start = GraphToLocal(*SourcePosition + FVector2D(NodeWidth * 0.75f, 0.0f));
				End = GraphToLocal(*SourcePosition + FVector2D(NodeWidth * 0.25f, 0.0f));
				Control1 = Start + FVector2D(0.0f, -70.0f * Zoom);
				Control2 = End + FVector2D(0.0f, -70.0f * Zoom);
			}
			else
			{
				Start = GraphToLocal(*SourcePosition + FVector2D(NodeWidth, NodeHeight * 0.5f));
				End = GraphToLocal(*TargetPosition + FVector2D(0.0f, NodeHeight * 0.5f));
				const float Reach = FMath::Max(60.0f, FMath::Abs(End.X - Start.X) * 0.4f) * Zoom;
				Control1 = Start + FVector2D(Reach, 0.0f);
				Control2 = End - FVector2D(Reach, 0.0f);
			}

			const bool bSelected = StateIndex == SelectedState && FragmentIndex == SelectedFragment;
			FSlateDrawElement::MakeCubicBezierSpline(OutDrawElements, LayerId, FullWidget, Start, Control1, Control2,
				End, bSelected ? 3.0f : 1.6f, ESlateDrawEffect::None,
				bSelected ? SelectedColor : EdgeColor);

			const FVector2D Midpoint = (Start + Control1 * 3.0f + Control2 * 3.0f + End) / 8.0f;
			FSlateDrawElement::MakeText(OutDrawElements, LayerId + 1,
				Geometry.ToPaintGeometry(FVector2f(70.0f, 14.0f), FSlateLayoutTransform(FVector2f(Midpoint.X, Midpoint.Y - 14.0f))),
				FString::Printf(TEXT("#%d"), FragmentIndex), Font, ESlateDrawEffect::None, SubtleText);
		}
	}

	// Nodes.
	for (int32 StateIndex = 0; StateIndex < Model->NumStates(); ++StateIndex)
	{
		const FFluxPrimeStateDataEditor* State = Model->GetState(StateIndex);
		if (!State) continue;
		const FVector2D* Position = Positions.Find(State->IdentityState);
		if (!Position) continue;

		const FVector2D Local = GraphToLocal(*Position);
		const FVector2D Size(NodeWidth * Zoom, NodeHeight * Zoom);

		FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 2,
			Geometry.ToPaintGeometry(FVector2f(Size.X, Size.Y), FSlateLayoutTransform(1.0f, FVector2f(Local.X, Local.Y))),
			White, ESlateDrawEffect::None,
			StateIndex == SelectedState ? SelectedColor : NodeColor);

		FSlateDrawElement::MakeText(OutDrawElements, LayerId + 3,
			Geometry.ToPaintGeometry(FVector2f(Size.X - 12.0f * Zoom, 18.0f), FSlateLayoutTransform(FVector2f(Local.X + 8.0f * Zoom, Local.Y + 8.0f * Zoom))),
			NodeTitle(StateIndex), Font, ESlateDrawEffect::None, NodeText);

		FSlateDrawElement::MakeText(OutDrawElements, LayerId + 3,
			Geometry.ToPaintGeometry(FVector2f(Size.X - 12.0f * Zoom, 16.0f), FSlateLayoutTransform(FVector2f(Local.X + 8.0f * Zoom, Local.Y + 30.0f * Zoom))),
			NodeSubtitle(StateIndex), Font, ESlateDrawEffect::None, SubtleText);
	}
}

FString SFluxPrimeStateGraphPanel::NodeTitle(int32 StateIndex) const
{
	const FFluxPrimeStateDataEditor* State = Model ? Model->GetState(StateIndex) : nullptr;
	return State ? ShortTag(State->IdentityState) : FString();
}

FString SFluxPrimeStateGraphPanel::NodeSubtitle(int32 StateIndex) const
{
	const FFluxPrimeStateDataEditor* State = Model ? Model->GetState(StateIndex) : nullptr;
	if (!State) return FString();

	const UScriptStruct* StateType = State->State.GetScriptStruct();
	const int32 Transitions = Model->NumTransitions(StateIndex);
	return FString::Printf(TEXT("%s | %d arrows"), StateType ? *StateType->GetName() : TEXT("no logic"), Transitions);
}

void SFluxPrimeStateGraphPanel::RebuildTransitionList()
{
	if (!TransitionList.IsValid()) return;
	TransitionList->ClearChildren();

	if (!Model || SelectedState == INDEX_NONE)
	{
		TransitionList->AddSlot().Padding(4.0f)
		[SNew(STextBlock).AutoWrapText(true).Text(LOCTEXT("PickState", "Select a state to list its outgoing arrows."))];
		return;
	}

	const int32 NumFragments = Model->NumTransitions(SelectedState);
	if (NumFragments == 0)
	{
		TransitionList->AddSlot().Padding(4.0f)
		[SNew(STextBlock).AutoWrapText(true).Text(LOCTEXT("NoArrows", "No outgoing arrows yet. Use + Add Transition."))];
	}

	for (int32 Index = 0; Index < NumFragments; ++Index)
	{
		const FFluxPrimeTransitionFragment* Fragment = Model->GetTransition(SelectedState, Index);
		if (!Fragment) continue;

		const UScriptStruct* Condition = Fragment->TransitionFragment.GetScriptStruct();
		const FLinearColor Tint = Index == SelectedFragment ? SelectedColor : FLinearColor::White;
		const FString Label = FString::Printf(TEXT("#%d  %s -> %s (%s)"), Index,
			*ShortTag(Fragment->FromStateTag), *ShortTag(Fragment->ToStateTag),
			Condition ? *Condition->GetName() : TEXT("none"));

		TransitionList->AddSlot().Padding(2.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity_Lambda([Tint] { return Tint; })
			.Text(FText::FromString(Label))
			.OnClicked_Lambda([this, Index]
			{
				SelectedFragment = Index;
				RebuildTransitionList();
				RefreshInspector();
				bDirty = true;
				return FReply::Handled();
			})
		];
	}
}

void SFluxPrimeStateGraphPanel::RefreshInspector()
{
	if (!Inspector.IsValid() || !Model || !Model->GetIdentity()) return;

	if (SelectedFragment != INDEX_NONE && SelectedState != INDEX_NONE)
	{
		FInstancedStruct* Fragment = nullptr;
		if (FFluxPrimeBaseStateTransition* Wrapper = const_cast<FFluxPrimeBaseStateTransition*>(Model->GetTransitionWrapper(SelectedState)))
		{
#if WITH_EDITOR
			Fragment = Wrapper->GetMutableTransitionFragment(SelectedFragment);
#endif
		}

		if (Fragment)
		{
			Inspector->SetStructureData(MakeShared<FStructOnScope>(TBaseStructure<FInstancedStruct>::Get(),
				reinterpret_cast<uint8*>(Fragment)));
			return;
		}
	}

	if (FFluxPrimeStateDataEditor* State = const_cast<FFluxPrimeStateDataEditor*>(Model->GetState(SelectedState)))
	{
		Inspector->SetStructureData(MakeShared<FStructOnScope>(FFluxPrimeStateDataEditor::StaticStruct(),
			reinterpret_cast<uint8*>(State)));
		return;
	}

	Inspector->SetStructureData(nullptr);
}

TSharedRef<SWidget> SFluxPrimeStateGraphPanel::MakeStateTypeMenu()
{
	FMenuBuilder Menu(true, nullptr);
	const FName Domain = Model ? Model->GetDomainName() : NAME_None;

	int32 Count = 0;
	for (const UScriptStruct* Type : FFluxPrimeStateMachineRegistry::Get().GetRegisteredStateStructs(Domain))
	{
		if (!Type) continue;
		Menu.AddMenuEntry(FText::FromString(Type->GetName()), FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([this, Type] { AddStateOfType(Type); })));
		++Count;
	}

	if (Count == 0)
	{
		Menu.AddMenuEntry(LOCTEXT("NoStateTypes", "No registered state structs"), FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction(), FCanExecuteAction::CreateLambda([] { return false; })));
	}

	return Menu.MakeWidget();
}

TSharedRef<SWidget> SFluxPrimeStateGraphPanel::MakeTargetStateMenu()
{
	FMenuBuilder Menu(true, nullptr);
	if (!Model) return Menu.MakeWidget();

	int32 Count = 0;
	for (int32 Index = 0; Index < Model->NumStates(); ++Index)
	{
		const FFluxPrimeStateDataEditor* State = Model->GetState(Index);
		if (!State) continue;

		const FGameplayTag Target = State->IdentityState;
		Menu.AddMenuEntry(FText::FromString(ShortTag(Target)), FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([this, Target] { AddTransitionTo(Target); })));
		++Count;
	}

	if (Count == 0)
	{
		Menu.AddMenuEntry(LOCTEXT("NoTargets", "Add a state first"), FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction(), FCanExecuteAction::CreateLambda([] { return false; })));
	}

	return Menu.MakeWidget();
}

TSharedRef<SWidget> SFluxPrimeStateGraphPanel::MakeConditionMenu()
{
	FMenuBuilder Menu(true, nullptr);
	const FName Domain = Model ? Model->GetDomainName() : NAME_None;

	int32 Count = 0;
	for (const UScriptStruct* Type : FFluxPrimeStateMachineRegistry::Get().GetRegisteredTransitionStructs(Domain))
	{
		if (!Type) continue;
		Menu.AddMenuEntry(FText::FromString(Type->GetName()), FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([this, Type] { RetypeSelected(Type); })));
		++Count;
	}

	if (Count == 0)
	{
		Menu.AddMenuEntry(LOCTEXT("NoConditions", "No registered transition conditions"), FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction(), FCanExecuteAction::CreateLambda([] { return false; })));
	}

	return Menu.MakeWidget();
}

void SFluxPrimeStateGraphPanel::AddStateOfType(const UScriptStruct* StateType)
{
	if (!Model || !TagInput.IsValid()) return;

	if (GEditor && GEditor->PlayWorld)
	{
		SetStatus(TEXT("State editing is disabled while Play In Editor is running."));
		return;
	}

	const FName TagName(*TagInput->GetText().ToString().TrimStartAndEnd());
	const FGameplayTag StateTag = FGameplayTag::RequestGameplayTag(TagName, false);
	if (!StateTag.IsValid())
	{
		SetStatus(FString::Printf(TEXT("'%s' is not a registered gameplay tag."), *TagName.ToString()));
		return;
	}

	FString Error;
	const int32 Index = Model->AddState(StateTag, StateType, Error);
	SetStatus(Error.IsEmpty() ? FString::Printf(TEXT("Added state '%s'."), *ShortTag(StateTag)) : Error);
	if (Index != INDEX_NONE)
	{
		AutoArrange();
		SelectStateAt(Index);
	}
	Refresh();
}

void SFluxPrimeStateGraphPanel::AddTransitionTo(const FGameplayTag& TargetTag)
{
	if (!Model || SelectedState == INDEX_NONE) return;
	const FFluxPrimeStateDataEditor* State = Model->GetState(SelectedState);
	if (!State) return;

	const UScriptStruct* Condition = FirstConditionForDomain(Model->GetDomainName());
	FString Error;
	const int32 Index = Model->AddTransition(SelectedState, State->IdentityState, TargetTag, Condition, Error);
	SetStatus(Error.IsEmpty() ? TEXT("Arrow added.") : Error);
	if (Index != INDEX_NONE)
	{
		SelectedFragment = Index;
		RebuildTransitionList();
		RefreshInspector();
	}
	Refresh();
}

void SFluxPrimeStateGraphPanel::RetypeSelected(const UScriptStruct* ConditionType)
{
	if (!Model || SelectedState == INDEX_NONE || SelectedFragment == INDEX_NONE) return;

	FString Error;
	Model->RetypeTransition(SelectedState, SelectedFragment, ConditionType, Error);
	SetStatus(Error.IsEmpty() ? TEXT("Condition changed.") : Error);
	RebuildTransitionList();
	RefreshInspector();
	Refresh();
}

void SFluxPrimeStateGraphPanel::DeleteSelection()
{
	if (!Model || SelectedState == INDEX_NONE) return;

	FString Error;
	if (SelectedFragment != INDEX_NONE)
	{
		Model->RemoveTransition(SelectedState, SelectedFragment, Error);
		SelectedFragment = INDEX_NONE;
	}
	else
	{
		Model->RemoveState(SelectedState, Error);
		SelectedState = INDEX_NONE;
	}

	SetStatus(Error.IsEmpty() ? TEXT("Deleted.") : Error);
	Refresh();
}

void SFluxPrimeStateGraphPanel::MoveSelected(int32 Offset)
{
	if (!Model || SelectedState == INDEX_NONE || SelectedFragment == INDEX_NONE) return;

	FString Error;
	Model->MoveTransitionPriority(SelectedState, SelectedFragment, Offset, Error);
	if (Error.IsEmpty()) SelectedFragment += Offset;

	SetStatus(Error.IsEmpty() ? TEXT("Priority changed.") : Error);
	RebuildTransitionList();
	RefreshInspector();
	Refresh();
}

#undef LOCTEXT_NAMESPACE
