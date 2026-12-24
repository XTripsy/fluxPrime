// Copyright Epic Games, Inc. All Rights Reserved.

#include "Workbench/FluxPrimeStateGraphPanel.h"

#include "Details/FluxPrimeDataConfigCustomization.h"
#include "Editor.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "IDetailsView.h"
#include "IStructureDataProvider.h"
#include "IStructureDetailsView.h"
#include "Layout/Clipping.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "SGameplayTagCombo.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "Settings/FluxPrimeWorkbenchUserSettings.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Textures/SlateShaderResource.h"
#include "UObject/StructOnScope.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Workbench/FluxPrimeWorkbenchSession.h"

#define LOCTEXT_NAMESPACE "FluxPrimeStateGraphPanel"

namespace
{
const FLinearColor EdgeColor(0.55f, 0.60f, 0.70f, 1.0f);
const FLinearColor HoveredEdgeColor(0.45f, 0.78f, 1.0f, 1.0f);
const FLinearColor NodeColor(0.13f, 0.14f, 0.16f, 1.0f);
const FLinearColor HoveredNodeColor(0.18f, 0.21f, 0.26f, 1.0f);
const FLinearColor SelectedColor(0.10f, 0.42f, 0.80f, 1.0f);
const FLinearColor BadgeFillColor(0.07f, 0.08f, 0.10f, 0.92f);
const FLinearColor BadgeSelectedFillColor(0.08f, 0.32f, 0.62f, 0.96f);
const FLinearColor BadgeHoveredFillColor(0.14f, 0.26f, 0.40f, 0.96f);
const FLinearColor NodeText(0.92f, 0.93f, 0.95f, 1.0f);
const FLinearColor SubtleText(0.66f, 0.69f, 0.74f, 1.0f);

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

FSlateFontInfo MakeTitleFont()
{
	return FCoreStyle::GetDefaultFontStyle("Bold", 10);
}

FSlateFontInfo MakeSubtitleFont()
{
	return FCoreStyle::GetDefaultFontStyle("Regular", 9);
}

FSlateFontInfo MakeBadgeFont()
{
	return FCoreStyle::GetDefaultFontStyle("Bold", 8);
}

FVector2D MeasureTextSafe(const FString& Text, const FSlateFontInfo& Font)
{
	if (FSlateApplication::IsInitialized())
	{
		if (const FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer())
		{
			return Renderer->GetFontMeasureService()->Measure(Text, Font);
		}
	}
	return FVector2D(
		static_cast<double>(Text.Len()) * static_cast<double>(Font.Size) * 0.65,
		static_cast<double>(Font.Size) * 1.4);
}
}

/** Paints edges/nodes and owns canvas input: pan, zoom, node drags, hover, and edge picking. */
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

		SetToolTipText(TAttribute<FText>::CreateLambda([WeakOwner = Owner]() -> FText
		{
			if (const TSharedPtr<SFluxPrimeStateGraphPanel> Pinned = WeakOwner.Pin())
			{
				return Pinned->GetCanvasToolTipText();
			}
			return FText::GetEmpty();
		}));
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
			return OwnLayer + 6;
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

	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override
	{
		SCompoundWidget::OnMouseLeave(MouseEvent);
		if (const TSharedPtr<SFluxPrimeStateGraphPanel> Pinned = Owner.Pin())
		{
			Pinned->OnCanvasMouseLeave();
		}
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
		if (const TSharedPtr<SFluxPrimeStateGraphPanel> Pinned = Owner.Pin())
		{
			if (Pinned->IsDraggingNode()) return FCursorReply::Cursor(EMouseCursor::CardinalCross);
			if (Pinned->IsHoveringEdge()) return FCursorReply::Cursor(EMouseCursor::Hand);
		}
		return FCursorReply::Cursor(EMouseCursor::Default);
	}

private:
	TWeakPtr<SFluxPrimeStateGraphPanel> Owner;
};

void SFluxPrimeStateGraphPanel::Construct(const FArguments& InArgs)
{
	WeakSession = InArgs._Session;
	Model = MakeUnique<FFluxPrimeStateGraphModel>(nullptr, NAME_None);

	FDetailsViewArgs DetailsArgs;
	DetailsArgs.bAllowSearch = false;
	DetailsArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsArgs.NotifyHook = this;
	FStructureDetailsViewArgs StructureArgs;
	StructureArgs.bShowObjects = true;
	StructureArgs.bShowAssets = true;
	StructureArgs.bShowClasses = true;
	StructureArgs.bShowInterfaces = false;

	Inspector = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
		.CreateStructureDetailView(DetailsArgs, StructureArgs, nullptr);

	if (IDetailsView* DetailsView = Inspector->GetDetailsView())
	{
		TWeakPtr<FFluxPrimeWorkbenchSession> CapturedSession = WeakSession;
		DetailsView->RegisterInstancedCustomPropertyTypeLayout(
			FFluxPrimeDataConfig::StaticStruct()->GetFName(),
			FOnGetPropertyTypeCustomizationInstance::CreateLambda([CapturedSession]
			{
				return FFluxPrimeDataConfigCustomization::MakeInstance(CapturedSession);
			}));
		DetailsView->SetIsPropertyEditingEnabledDelegate(
			FIsPropertyEditingEnabled::CreateLambda([] { return !IsPIE(); }));
	}

	Inspector->GetOnFinishedChangingPropertiesDelegate().AddSP(
		this, &SFluxPrimeStateGraphPanel::OnInspectorFinishedChangingProperties);

	if (GEditor)
	{
		GEditor->RegisterForUndo(this);
	}

	const FString RootFilter = GetDefault<UFluxPrimeEditorSettings>()->StateTagRootFilter;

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
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2.0f, 0.0f)
			[
				SNew(SBox)
				.MinDesiredWidth(200.0f)
				.IsEnabled(this, &SFluxPrimeStateGraphPanel::CanEditGraph)
				[
					SAssignNew(TagPicker, SGameplayTagCombo)
					.Filter(RootFilter)
					.SettingsName(TEXT("FluxPrimeStateGraphNewStateTag"))
					.Tag_Lambda([this] { return SelectedNewStateTag; })
					.OnTagChanged_Lambda([this](const FGameplayTag NewTag) { SelectedNewStateTag = NewTag; })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SComboButton)
				.ButtonContent()[SNew(STextBlock).Text(LOCTEXT("AddState", "+ Add State"))]
				.OnGetMenuContent(this, &SFluxPrimeStateGraphPanel::MakeStateTypeMenu)
				.IsEnabled(this, &SFluxPrimeStateGraphPanel::CanEditGraph)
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
				.IsEnabled(this, &SFluxPrimeStateGraphPanel::HasSelectedState)
				.OnClicked_Lambda([this] { DeleteSelection(); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton).Text(LOCTEXT("AutoArrange", "Auto-Arrange"))
				.IsEnabled(this, &SFluxPrimeStateGraphPanel::HasAnyStates)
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
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(2.0f, 2.0f, 2.0f, 0.0f)
					[
						SNew(SBorder)
						.Visibility(this, &SFluxPrimeStateGraphPanel::GetTransitionHeaderVisibility)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
						.Padding(FMargin(6.0f, 4.0f))
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(this, &SFluxPrimeStateGraphPanel::GetTransitionHeaderText)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
								.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)
							[
								SNew(SComboButton)
								.ButtonContent()[SNew(STextBlock).Text(LOCTEXT("HeaderCondition", "Condition"))]
								.ToolTipText(LOCTEXT("HeaderConditionTooltip", "Change the transition condition struct for this edge."))
								.OnGetMenuContent(this, &SFluxPrimeStateGraphPanel::MakeConditionMenu)
								.IsEnabled(this, &SFluxPrimeStateGraphPanel::HasSelectedFragment)
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f, 0.0f, 0.0f)
							[
								SNew(SButton)
								.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
								.Text(LOCTEXT("BackToState", "Back to State"))
								.ToolTipText(LOCTEXT("BackToStateTooltip", "Inspect the owning state instead of this transition."))
								.OnClicked_Lambda([this]
								{
									SelectStateAt(SelectedState);
									return FReply::Handled();
								})
							]
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(6.0f, 4.0f)
					[
						SNew(STextBlock)
						.Visibility(this, &SFluxPrimeStateGraphPanel::GetEmptyFragmentNoticeVisibility)
						.AutoWrapText(true)
						.Text(LOCTEXT("EmptyTransitionFragmentNotice",
							"No transition condition struct is assigned to this edge. Use Condition above to choose a registered condition."))
					]
					+ SVerticalBox::Slot().FillHeight(1.0f)
					[Inspector->GetWidget().ToSharedRef()]
				]
			]
		]
	];

	Refresh();
}

SFluxPrimeStateGraphPanel::~SFluxPrimeStateGraphPanel()
{
	EndFallbackTransactionIfActive();
	if (GEditor)
	{
		GEditor->UnregisterForUndo(this);
	}
}

bool SFluxPrimeStateGraphPanel::IsPIE()
{
	return GEditor && GEditor->PlayWorld != nullptr;
}

bool SFluxPrimeStateGraphPanel::CanEditGraph() const
{
	return !IsPIE() && Model && Model->GetIdentity() != nullptr;
}

void SFluxPrimeStateGraphPanel::SetIdentity(UFluxPrimeStateConfiguration* InIdentity, FName InDomainName)
{
	const bool bSameTarget = Model.IsValid()
		&& Model->GetIdentity() == InIdentity
		&& Model->GetDomainName() == InDomainName;

	if (bSameTarget)
	{
		Refresh(/*bForceRebindInspector=*/false);
		return;
	}

	Model = MakeUnique<FFluxPrimeStateGraphModel>(InIdentity, InDomainName);
	SelectedState = INDEX_NONE;
	SelectedFragment = INDEX_NONE;
	HoveredNode = INDEX_NONE;
	HoveredEdge = FFluxPrimeGraphEdgeId();
	LastBoundStructType = nullptr;
	LastBoundStructMemory = nullptr;
	Positions.Reset();
	CachedNodes.Reset();
	CachedEdges.Reset();
	bGeometryDirty = true;
	bDirty = true;
	Refresh(/*bForceRebindInspector=*/true);
}

void SFluxPrimeStateGraphPanel::ForceRefreshInspector()
{
	RefreshInspector(/*bForceRebind=*/true);
	if (Inspector.IsValid())
	{
		if (IDetailsView* DetailsView = Inspector->GetDetailsView())
		{
			DetailsView->ForceRefresh();
		}
	}
}

const UScriptStruct* SFluxPrimeStateGraphPanel::GetInspectedScriptStruct() const
{
	if (!Inspector.IsValid()) return nullptr;
	const TSharedPtr<const IStructureDataProvider> Provider = Inspector->GetStructureProvider();
	return Provider.IsValid() ? Cast<const UScriptStruct>(Provider->GetBaseStructure()) : nullptr;
}

void SFluxPrimeStateGraphPanel::PostUndo(bool bSuccess)
{
	if (!bSuccess) return;
	bGeometryDirty = true;
	Refresh(/*bForceRebindInspector=*/true);
}

void SFluxPrimeStateGraphPanel::PostRedo(bool bSuccess)
{
	if (!bSuccess) return;
	bGeometryDirty = true;
	Refresh(/*bForceRebindInspector=*/true);
}

void SFluxPrimeStateGraphPanel::NotifyPreChange(FProperty* PropertyAboutToChange)
{
	HandleInspectorPreChange();
}

void SFluxPrimeStateGraphPanel::NotifyPreChange(FEditPropertyChain* PropertyAboutToChange)
{
	HandleInspectorPreChange();
}

void SFluxPrimeStateGraphPanel::NotifyPostChange(const FPropertyChangedEvent& PropertyChangedEvent, FProperty* PropertyThatChanged)
{
	HandleInspectorPostChange(PropertyChangedEvent);
}

void SFluxPrimeStateGraphPanel::NotifyPostChange(const FPropertyChangedEvent& PropertyChangedEvent, FEditPropertyChain* PropertyThatChanged)
{
	HandleInspectorPostChange(PropertyChangedEvent);
}

void SFluxPrimeStateGraphPanel::HandleInspectorPreChange()
{
	UFluxPrimeStateConfiguration* Identity = Model ? Model->GetIdentity() : nullptr;
	if (!Identity || IsPIE())
	{
		return;
	}

	PreEditStateIndex = SelectedState;
	PreEditIdentityStateTag = FGameplayTag();
	if (const FFluxPrimeStateDataEditor* State = Model->GetState(SelectedState))
	{
		PreEditIdentityStateTag = State->IdentityState;
	}

	if (!GUndo && GEditor && GEditor->Trans && ActiveFallbackTransactionIndex == INDEX_NONE)
	{
		ActiveFallbackTransactionIndex = GEditor->BeginTransaction(
			LOCTEXT("EditStateGraphProperty", "Edit State Machine Property"));
	}

	Identity->Modify();
}

void SFluxPrimeStateGraphPanel::HandleInspectorPostChange(const FPropertyChangedEvent& PropertyChangedEvent)
{
	UFluxPrimeStateConfiguration* Identity = Model ? Model->GetIdentity() : nullptr;
	if (!Identity)
	{
		EndFallbackTransactionIfActive();
		PreEditStateIndex = INDEX_NONE;
		PreEditIdentityStateTag = FGameplayTag();
		return;
	}

	if (PreEditStateIndex != INDEX_NONE && PreEditIdentityStateTag.IsValid())
	{
		if (const FFluxPrimeStateDataEditor* State = Model->GetState(PreEditStateIndex))
		{
			if (State->IdentityState.IsValid() && State->IdentityState != PreEditIdentityStateTag)
			{
				MigrateNodePositionTag(PreEditIdentityStateTag, State->IdentityState);
			}
		}
	}
	PreEditStateIndex = INDEX_NONE;
	PreEditIdentityStateTag = FGameplayTag();

	Identity->MarkPackageDirty();
	EndFallbackTransactionIfActive();

	if (!bBroadcastingPropertyChange)
	{
		TGuardValue<bool> BroadcastGuard(bBroadcastingPropertyChange, true);
		FPropertyChangedEvent MutableEvent = PropertyChangedEvent;
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Identity, MutableEvent);
	}

	bGeometryDirty = true;
	bDirty = true;
	LastStateCount = Model->NumStates();
	LastGraphSignature = ComputeGraphSignature();

	if (PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive)
	{
		ValidateSelection();
		RebuildTransitionList();
		const FString Validation = ValidateCurrentGraph();
		SetStatus(Validation.IsEmpty()
			? FString::Printf(TEXT("%d states. Left-drag nodes, click edges to inspect, right-drag to pan, wheel to zoom."), Model->NumStates())
			: Validation);
	}
}

void SFluxPrimeStateGraphPanel::OnInspectorFinishedChangingProperties(const FPropertyChangedEvent& PropertyChangedEvent)
{
	if (!Model || !Model->GetIdentity()) return;
	bGeometryDirty = true;
	bDirty = true;
	if (PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive)
	{
		ValidateSelection();
		RebuildTransitionList();
	}
}

void SFluxPrimeStateGraphPanel::EndFallbackTransactionIfActive()
{
	if (ActiveFallbackTransactionIndex != INDEX_NONE)
	{
		if (GEditor)
		{
			GEditor->EndTransaction();
		}
		ActiveFallbackTransactionIndex = INDEX_NONE;
	}
}

void SFluxPrimeStateGraphPanel::ValidateSelection()
{
	if (!Model)
	{
		SelectedState = INDEX_NONE;
		SelectedFragment = INDEX_NONE;
		HoveredNode = INDEX_NONE;
		HoveredEdge = FFluxPrimeGraphEdgeId();
		return;
	}

	const int32 NumStates = Model->NumStates();
	FFluxPrimeStateGraphGeometry::SanitizeSelection(
		NumStates,
		[this](int32 StateIdx) { return Model->NumTransitions(StateIdx); },
		SelectedState,
		SelectedFragment,
		HoveredEdge);

	if (HoveredNode < 0 || HoveredNode >= NumStates)
	{
		HoveredNode = INDEX_NONE;
	}
}

uint32 SFluxPrimeStateGraphPanel::ComputeGraphSignature() const
{
	if (!Model || !Model->GetIdentity()) return 0;

	uint32 Hash = GetTypeHash(Model->NumStates());
	for (int32 StateIdx = 0; StateIdx < Model->NumStates(); ++StateIdx)
	{
		const FFluxPrimeStateDataEditor* State = Model->GetState(StateIdx);
		if (!State) continue;
		Hash = HashCombine(Hash, GetTypeHash(State->IdentityState));
		Hash = HashCombine(Hash, PointerHash(State->State.GetScriptStruct()));
		Hash = HashCombine(Hash, PointerHash(State->Transition.GetScriptStruct()));

		const int32 NumTransitions = Model->NumTransitions(StateIdx);
		Hash = HashCombine(Hash, GetTypeHash(NumTransitions));
		for (int32 FragIdx = 0; FragIdx < NumTransitions; ++FragIdx)
		{
			if (const FFluxPrimeTransitionFragment* Frag = Model->GetTransition(StateIdx, FragIdx))
			{
				Hash = HashCombine(Hash, GetTypeHash(Frag->FromStateTag));
				Hash = HashCombine(Hash, GetTypeHash(Frag->ToStateTag));
				Hash = HashCombine(Hash, PointerHash(Frag->TransitionFragment.GetScriptStruct()));
			}
		}
	}
	return Hash;
}

void SFluxPrimeStateGraphPanel::Refresh(const bool bForceRebindInspector)
{
	if (!Model) return;

	Model->SetReadOnly(IsPIE());
	ResolvePositions();

	LastStateCount = Model->NumStates();
	LastGraphSignature = ComputeGraphSignature();
	bGeometryDirty = true;
	bDirty = true;

	ValidateSelection();
	RebuildTransitionList();
	RefreshInspector(bForceRebindInspector);

	const FString Validation = ValidateCurrentGraph();
	SetStatus(Validation.IsEmpty()
		? FString::Printf(TEXT("%d states. Left-drag nodes, click edges to inspect, right-drag to pan, wheel to zoom."), Model->NumStates())
		: Validation);
}

void SFluxPrimeStateGraphPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	if (!Model) return;

	// Sync PIE read-only guard both when PIE starts and when PIE stops.
	Model->SetReadOnly(IsPIE());

	const int32 CurrentStateCount = Model->NumStates();
	const uint32 CurrentSignature = ComputeGraphSignature();
	if (CurrentStateCount != LastStateCount || CurrentSignature != LastGraphSignature)
	{
		if (CurrentStateCount > LastStateCount) AutoArrange();
		Refresh(/*bForceRebindInspector=*/true);
	}

	if (bDirty)
	{
		bDirty = false;
		if (Canvas.IsValid())
		{
			Canvas->Invalidate(EInvalidateWidgetReason::Paint);
		}
	}
}

void SFluxPrimeStateGraphPanel::ResolvePositions()
{
	Positions.Reset();
	if (!Model || !Model->GetIdentity()) return;

	const UFluxPrimeWorkbenchUserSettings* Settings = GetDefault<UFluxPrimeWorkbenchUserSettings>();

	TArray<FVector2D> MeasuredSizes;
	MeasuredSizes.Reserve(Model->NumStates());
	const FSlateFontInfo TitleFont = MakeTitleFont();
	const FSlateFontInfo SubtitleFont = MakeSubtitleFont();
	for (int32 Index = 0; Index < Model->NumStates(); ++Index)
	{
		const float TitleW = static_cast<float>(MeasureTextSafe(NodeTitle(Index), TitleFont).X);
		const float SubW = static_cast<float>(MeasureTextSafe(NodeSubtitle(Index), SubtitleFont).X);
		MeasuredSizes.Add(FVector2D(
			FFluxPrimeStateGraphGeometry::ComputeNodeWidth(TitleW, SubW),
			FFluxPrimeStateGraphGeometry::NodeHeight));
	}
	const FVector2D Spacing = FFluxPrimeStateGraphGeometry::ComputeAutoArrangeSpacing(MeasuredSizes);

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
		const FVector2D Generated(
			static_cast<double>(Index % Columns) * Spacing.X,
			static_cast<double>(Index / Columns) * Spacing.Y);
		Positions.Add(State->IdentityState, Generated);
	}
}

void SFluxPrimeStateGraphPanel::AutoArrange()
{
	if (!Model || !Model->GetIdentity()) return;

	TArray<FVector2D> NodeSizes;
	NodeSizes.Reserve(Model->NumStates());
	const FSlateFontInfo TitleFont = MakeTitleFont();
	const FSlateFontInfo SubtitleFont = MakeSubtitleFont();
	for (int32 Index = 0; Index < Model->NumStates(); ++Index)
	{
		const float TitleW = static_cast<float>(MeasureTextSafe(NodeTitle(Index), TitleFont).X);
		const float SubW = static_cast<float>(MeasureTextSafe(NodeSubtitle(Index), SubtitleFont).X);
		NodeSizes.Add(FVector2D(
			FFluxPrimeStateGraphGeometry::ComputeNodeWidth(TitleW, SubW),
			FFluxPrimeStateGraphGeometry::NodeHeight));
	}
	const FVector2D Spacing = FFluxPrimeStateGraphGeometry::ComputeAutoArrangeSpacing(NodeSizes);

	const int32 Columns = FMath::Max(1, FMath::CeilToInt(FMath::Sqrt(static_cast<double>(FMath::Max(1, Model->NumStates())))));
	for (int32 Index = 0; Index < Model->NumStates(); ++Index)
	{
		const FFluxPrimeStateDataEditor* State = Model->GetState(Index);
		if (!State) continue;
		Positions.Add(State->IdentityState, FVector2D(
			static_cast<double>(Index % Columns) * Spacing.X,
			static_cast<double>(Index / Columns) * Spacing.Y));
	}

	SavePositions();
	Pan = FVector2D(60.0, 60.0);
	Zoom = 1.0f;
	bGeometryDirty = true;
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

void SFluxPrimeStateGraphPanel::MigrateNodePositionTag(const FGameplayTag& OldTag, const FGameplayTag& NewTag)
{
	if (!Model || !Model->GetIdentity() || !OldTag.IsValid() || !NewTag.IsValid() || OldTag == NewTag)
	{
		return;
	}

	FVector2D PreservedPosition;
	const bool bHadLocal = Positions.RemoveAndCopyValue(OldTag, PreservedPosition);

	UFluxPrimeWorkbenchUserSettings* Settings = GetMutableDefault<UFluxPrimeWorkbenchUserSettings>();
	const FString OldKey = UFluxPrimeWorkbenchUserSettings::MakeNodePositionKey(Model->GetIdentity(), OldTag);
	const FString NewKey = UFluxPrimeWorkbenchUserSettings::MakeNodePositionKey(Model->GetIdentity(), NewTag);

	if (!bHadLocal)
	{
		if (const FVector2D* Stored = Settings->FindStateNodePosition(OldKey))
		{
			PreservedPosition = *Stored;
			Positions.Add(NewTag, PreservedPosition);
		}
	}
	else
	{
		Positions.Add(NewTag, PreservedPosition);
	}

	Settings->StateNodePositions.Remove(OldKey);
	if (const FVector2D* Migrated = Positions.Find(NewTag))
	{
		Settings->SetStateNodePosition(NewKey, *Migrated);
	}
	Settings->SaveConfig();
}

FString SFluxPrimeStateGraphPanel::ValidateCurrentGraph() const
{
	if (!Model || !Model->GetIdentity()) return TEXT("Drop a State Identity into the session to author states.");

	TArray<FString> Problems;
	TSet<FGameplayTag> AllAuthoredTags;
	for (int32 Index = 0; Index < Model->NumStates(); ++Index)
	{
		if (const FFluxPrimeStateDataEditor* State = Model->GetState(Index))
		{
			if (State->IdentityState.IsValid())
			{
				AllAuthoredTags.Add(State->IdentityState);
			}
		}
	}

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
			if (!Fragment.ToStateTag.IsValid() || !AllAuthoredTags.Contains(Fragment.ToStateTag))
			{
				Problems.Add(FString::Printf(TEXT("Warning: Transition '%s -> %s' targets a state tag not authored on this identity."),
					*Fragment.FromStateTag.ToString(), *Fragment.ToStateTag.ToString()));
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

void SFluxPrimeStateGraphPanel::RebuildCanvasGeometry() const
{
	CachedNodes.Reset();
	CachedEdges.Reset();
	bGeometryDirty = false;

	if (!Model || !Model->GetIdentity()) return;

	const FSlateFontInfo TitleFont = MakeTitleFont();
	const FSlateFontInfo SubtitleFont = MakeSubtitleFont();
	const FSlateFontInfo BadgeFont = MakeBadgeFont();

	TMap<FGameplayTag, int32> TagToNodeArrayIndex;
	CachedNodes.Reserve(Model->NumStates());

	for (int32 StateIndex = 0; StateIndex < Model->NumStates(); ++StateIndex)
	{
		const FFluxPrimeStateDataEditor* State = Model->GetState(StateIndex);
		if (!State) continue;
		const FVector2D* Position = Positions.Find(State->IdentityState);
		if (!Position) continue;

		const float TitleW = static_cast<float>(MeasureTextSafe(NodeTitle(StateIndex), TitleFont).X);
		const float SubW = static_cast<float>(MeasureTextSafe(NodeSubtitle(StateIndex), SubtitleFont).X);
		const float Width = FFluxPrimeStateGraphGeometry::ComputeNodeWidth(TitleW, SubW);

		FFluxPrimeGraphNodeRect Rect;
		Rect.StateIndex = StateIndex;
		Rect.StateTag = State->IdentityState;
		Rect.Position = *Position;
		Rect.Size = FVector2D(Width, FFluxPrimeStateGraphGeometry::NodeHeight);

		const int32 ArrayIndex = CachedNodes.Add(MoveTemp(Rect));
		TagToNodeArrayIndex.Add(State->IdentityState, ArrayIndex);
	}

	TArray<FFluxPrimeGraphEdgeInput> EdgeInputs;
	for (int32 NodeIdx = 0; NodeIdx < CachedNodes.Num(); ++NodeIdx)
	{
		const int32 StateIndex = CachedNodes[NodeIdx].StateIndex;
		const FFluxPrimeBaseStateTransition* Wrapper = Model->GetTransitionWrapper(StateIndex);
		if (!Wrapper) continue;

		const TArray<FFluxPrimeTransitionFragment>& Fragments = Wrapper->GetTransitionFragments();
		for (int32 FragmentIndex = 0; FragmentIndex < Fragments.Num(); ++FragmentIndex)
		{
			const int32* TargetNodeIdx = TagToNodeArrayIndex.Find(Fragments[FragmentIndex].ToStateTag);
			if (!TargetNodeIdx) continue;

			FFluxPrimeGraphEdgeInput Input;
			Input.Id = FFluxPrimeGraphEdgeId{ StateIndex, FragmentIndex };
			Input.SourceNodeIndex = NodeIdx;
			Input.TargetNodeIndex = *TargetNodeIdx;
			Input.BadgeText = FString::Printf(TEXT("#%d"), FragmentIndex);
			EdgeInputs.Add(MoveTemp(Input));
		}
	}

	const float BadgeScale = FMath::Clamp(Zoom, 0.75f, 1.35f);
	CachedEdges = FFluxPrimeStateGraphGeometry::BuildEdgeGeometries(
		CachedNodes,
		EdgeInputs,
		Pan,
		Zoom,
		[&BadgeFont, BadgeScale](const FString& Label)
		{
			return MeasureTextSafe(Label, BadgeFont) * BadgeScale;
		});
}

int32 SFluxPrimeStateGraphPanel::HitTestNode(const FVector2D& GraphPosition) const
{
	if (!Model) return INDEX_NONE;
	if (bGeometryDirty) RebuildCanvasGeometry();

	for (int32 Index = CachedNodes.Num() - 1; Index >= 0; --Index)
	{
		const FFluxPrimeGraphNodeRect& Node = CachedNodes[Index];
		const FBox2D Bounds(Node.Position, Node.Position + Node.Size);
		if (Bounds.IsInside(GraphPosition)) return Node.StateIndex;
	}
	return INDEX_NONE;
}

FFluxPrimeGraphEdgeId SFluxPrimeStateGraphPanel::HitTestEdge(const FVector2D& LocalPosition) const
{
	if (!Model) return FFluxPrimeGraphEdgeId();
	if (bGeometryDirty) RebuildCanvasGeometry();
	return FFluxPrimeStateGraphGeometry::HitTestEdges(LocalPosition, CachedEdges);
}

void SFluxPrimeStateGraphPanel::SelectStateAt(int32 StateIndex)
{
	SelectedState = StateIndex;
	SelectedFragment = INDEX_NONE;
	ValidateSelection();
	RebuildTransitionList();
	RefreshInspector();
	bDirty = true;
}

void SFluxPrimeStateGraphPanel::SelectEdge(FFluxPrimeGraphEdgeId Edge)
{
	SelectedState = Edge.StateIndex;
	SelectedFragment = Edge.FragmentIndex;
	ValidateSelection();
	RebuildTransitionList();
	RefreshInspector();
	bDirty = true;
}

void SFluxPrimeStateGraphPanel::ClearSelection()
{
	SelectedState = INDEX_NONE;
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

	const int32 HitNodeIndex = HitTestNode(LocalToGraph(LocalPosition));
	if (HitNodeIndex != INDEX_NONE)
	{
		SelectStateAt(HitNodeIndex);
		if (const FFluxPrimeStateDataEditor* State = Model->GetState(HitNodeIndex))
		{
			if (const FVector2D* Position = Positions.Find(State->IdentityState))
			{
				bDraggingNode = true;
				DragOffset = LocalToGraph(LocalPosition) - *Position;
			}
		}
		return;
	}

	const FFluxPrimeGraphEdgeId HitEdgeId = HitTestEdge(LocalPosition);
	if (HitEdgeId.IsValid())
	{
		bDraggingNode = false;
		bDraggingPan = false;
		SelectEdge(HitEdgeId);
		return;
	}

	ClearSelection();
}

void SFluxPrimeStateGraphPanel::OnCanvasMouseMove(const FVector2D& LocalPosition)
{
	if (bDraggingPan)
	{
		Pan += LocalPosition - LastMouseLocal;
		LastMouseLocal = LocalPosition;
		bGeometryDirty = true;
		bDirty = true;
		return;
	}

	if (bDraggingNode)
	{
		if (!Model || SelectedState == INDEX_NONE) return;
		const FFluxPrimeStateDataEditor* State = Model->GetState(SelectedState);
		if (!State) return;

		Positions.Add(State->IdentityState, LocalToGraph(LocalPosition) - DragOffset);
		bGeometryDirty = true;
		bDirty = true;
		return;
	}

	if (!Model || !Model->GetIdentity()) return;

	const int32 NewHoveredNode = HitTestNode(LocalToGraph(LocalPosition));
	const FFluxPrimeGraphEdgeId NewHoveredEdge = (NewHoveredNode == INDEX_NONE)
		? HitTestEdge(LocalPosition)
		: FFluxPrimeGraphEdgeId();

	if (NewHoveredNode != HoveredNode || NewHoveredEdge != HoveredEdge)
	{
		HoveredNode = NewHoveredNode;
		HoveredEdge = NewHoveredEdge;
		bDirty = true;
	}
}

void SFluxPrimeStateGraphPanel::OnCanvasMouseUp()
{
	if (bDraggingNode) SavePositions();
	bDraggingNode = false;
	bDraggingPan = false;
}

void SFluxPrimeStateGraphPanel::OnCanvasMouseLeave()
{
	if (HoveredNode != INDEX_NONE || HoveredEdge.IsValid())
	{
		HoveredNode = INDEX_NONE;
		HoveredEdge = FFluxPrimeGraphEdgeId();
		bDirty = true;
	}
}

void SFluxPrimeStateGraphPanel::OnCanvasMouseWheel(const FVector2D& LocalPosition, float Delta)
{
	const FVector2D Anchored = LocalToGraph(LocalPosition);
	Zoom = FMath::Clamp(Zoom * (Delta > 0.0f ? 1.1f : 1.0f / 1.1f),
		FFluxPrimeStateGraphGeometry::MinZoom,
		FFluxPrimeStateGraphGeometry::MaxZoom);
	Pan = LocalPosition - Anchored * Zoom;
	bGeometryDirty = true;
	bDirty = true;
}

FText SFluxPrimeStateGraphPanel::GetCanvasToolTipText() const
{
	if (!Model || !Model->GetIdentity()) return FText::GetEmpty();

	if (HoveredNode != INDEX_NONE)
	{
		if (const FFluxPrimeStateDataEditor* State = Model->GetState(HoveredNode))
		{
			const UScriptStruct* StateType = State->State.GetScriptStruct();
			const int32 Transitions = Model->NumTransitions(HoveredNode);
			return FText::FromString(FString::Printf(
				TEXT("State: %s\nStruct: %s\nOutgoing: %s"),
				*State->IdentityState.ToString(),
				StateType ? *StateType->GetName() : TEXT("None"),
				*FFluxPrimeStateGraphGeometry::FormatArrowCount(Transitions)));
		}
	}

	if (HoveredEdge.IsValid())
	{
		if (const FFluxPrimeTransitionFragment* Fragment = Model->GetTransition(HoveredEdge.StateIndex, HoveredEdge.FragmentIndex))
		{
			const UScriptStruct* Condition = Fragment->TransitionFragment.GetScriptStruct();
			return FText::FromString(FString::Printf(
				TEXT("#%d  %s -> %s\nCondition: %s"),
				HoveredEdge.FragmentIndex,
				*Fragment->FromStateTag.ToString(),
				*Fragment->ToStateTag.ToString(),
				Condition ? *Condition->GetName() : TEXT("None")));
		}
	}

	return FText::GetEmpty();
}

void SFluxPrimeStateGraphPanel::PaintCanvas(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements,
	int32 LayerId) const
{
	if (!Model || !Model->GetIdentity()) return;

	const FSlateBrush* White = FAppStyle::GetBrush(TEXT("WhiteBrush"));
	if (!White) return;

	if (bGeometryDirty) RebuildCanvasGeometry();

	const FSlateFontInfo TitleFont = MakeTitleFont();
	const FSlateFontInfo SubtitleFont = MakeSubtitleFont();
	const FSlateFontInfo BadgeFont = MakeBadgeFont();
	const FPaintGeometry FullWidget = Geometry.ToPaintGeometry();
	const EFluxPrimeGraphZoomLOD ZoomLOD = FFluxPrimeStateGraphGeometry::ResolveZoomLOD(Zoom);

	FSlateRenderer* Renderer = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetRenderer() : nullptr;
	const FSlateBrush* WhiteTextureBrush = FAppStyle::GetBrush(TEXT("WhiteTexture"));
	if (!WhiteTextureBrush || WhiteTextureBrush == FAppStyle::GetDefaultBrush())
	{
		WhiteTextureBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));
	}
	const FSlateResourceHandle WhiteTexHandle =
		(Renderer && WhiteTextureBrush) ? Renderer->GetResourceHandle(*WhiteTextureBrush) : FSlateResourceHandle();
	const FSlateShaderResourceProxy* WhiteTexProxy = WhiteTexHandle.GetResourceProxy();
	const FVector2f WhiteUV = WhiteTexProxy
		? (WhiteTexProxy->StartUV + WhiteTexProxy->SizeUV * 0.5f)
		: FVector2f::ZeroVector;
	const FSlateRenderTransform& RenderTransform = Geometry.GetAccumulatedRenderTransform();
	const float BadgeScale = FMath::Clamp(Zoom, 0.75f, 1.35f);

	// Edges first, so nodes paint over them.
	for (const FFluxPrimeGraphEdgeGeometry& Edge : CachedEdges)
	{
		const bool bSelected = Edge.Id.StateIndex == SelectedState && Edge.Id.FragmentIndex == SelectedFragment;
		const bool bHovered = !bSelected && Edge.Id == HoveredEdge;
		const FLinearColor Color = bSelected ? SelectedColor : (bHovered ? HoveredEdgeColor : EdgeColor);
		const float Thickness = bSelected
			? FMath::Clamp(3.0f * FMath::Sqrt(Zoom), 2.0f, 4.5f)
			: (bHovered
				? FMath::Clamp(2.5f * FMath::Sqrt(Zoom), 1.8f, 3.8f)
				: FMath::Clamp(1.6f * FMath::Sqrt(Zoom), 1.2f, 2.5f));

		FSlateDrawElement::MakeCubicBezierSpline(
			OutDrawElements, LayerId, FullWidget,
			Edge.P0, Edge.P1, Edge.P2, Edge.CurveEnd,
			Thickness, ESlateDrawEffect::None, Color);

		// Solid filled arrowhead triangle aligned with the curve tangent at P3.
		// Uses WhiteTexture / GenericWhiteBox (real textured atlas brush) + centered atlas UV,
		// since WhiteBrush is an FSlateColorBrush with no texture resource handle.
		if (WhiteTexHandle.IsValid())
		{
			const FColor ArrowColor = Color.ToFColor(true);
			TArray<FSlateVertex> Verts;
			Verts.Reserve(3);
			Verts.Add(FSlateVertex::Make(RenderTransform, FVector2f(Edge.ArrowTip), WhiteUV, ArrowColor));
			Verts.Add(FSlateVertex::Make(RenderTransform, FVector2f(Edge.ArrowBaseLeft), WhiteUV, ArrowColor));
			Verts.Add(FSlateVertex::Make(RenderTransform, FVector2f(Edge.ArrowBaseRight), WhiteUV, ArrowColor));
			const TArray<SlateIndex> Indices = { 0, 1, 2 };
			FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId + 1, WhiteTexHandle, Verts, Indices, nullptr, 0, 0);
		}
		else
		{
			// Fallback chevron outline if no textured white brush is available.
			const TArray<FVector2D> ChevronPoints = { Edge.ArrowBaseLeft, Edge.ArrowTip, Edge.ArrowBaseRight, Edge.ArrowBaseLeft };
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, FullWidget, ChevronPoints,
				ESlateDrawEffect::None, Color, true, FMath::Max(2.0f, Thickness));
		}

		// Dark pill background + #index badge (Full LOD only).
		if (Edge.bHasBadge)
		{
			const FVector2D PillSize = Edge.BadgeRect.GetSize();
			const FLinearColor PillColor = bSelected
				? BadgeSelectedFillColor
				: (bHovered ? BadgeHoveredFillColor : BadgeFillColor);

			FSlateDrawElement::MakeBox(
				OutDrawElements, LayerId + 2,
				Geometry.ToPaintGeometry(FVector2f(PillSize), FSlateLayoutTransform(1.0f, FVector2f(Edge.BadgeRect.Min))),
				White, ESlateDrawEffect::None, PillColor);

			const FVector2D MeasuredLabel = MeasureTextSafe(Edge.BadgeText, BadgeFont) * BadgeScale;
			const FVector2D TextPos = Edge.BadgeRect.Min + (PillSize - MeasuredLabel) * 0.5;
			FSlateDrawElement::MakeText(
				OutDrawElements, LayerId + 3,
				Geometry.ToPaintGeometry(
					FVector2f(PillSize / BadgeScale),
					FSlateLayoutTransform(BadgeScale, FVector2f(TextPos))),
				Edge.BadgeText, BadgeFont, ESlateDrawEffect::None,
				bSelected || bHovered ? NodeText : SubtleText);
		}
	}

	// Nodes with smooth float-scaled layout transforms and strict per-node clipping.
	for (const FFluxPrimeGraphNodeRect& Node : CachedNodes)
	{
		const FBox2D LocalBounds = FFluxPrimeStateGraphGeometry::ComputeNodeLocalBounds(
			Node.Position, Node.Size, Pan, Zoom);
		const FVector2D Local = LocalBounds.Min;
		const FVector2D LocalSize = LocalBounds.GetSize();
		const FPaintGeometry NodePaintGeo = Geometry.ToPaintGeometry(
			FVector2f(LocalSize), FSlateLayoutTransform(1.0f, FVector2f(Local)));

		const bool bNodeSelected = Node.StateIndex == SelectedState && SelectedFragment == INDEX_NONE;
		const bool bNodeOwnsSelectedEdge = Node.StateIndex == SelectedState && SelectedFragment != INDEX_NONE;
		const bool bNodeHovered = Node.StateIndex == HoveredNode;
		const FLinearColor FillColor = bNodeSelected
			? SelectedColor
			: (bNodeOwnsSelectedEdge
				? FLinearColor(0.14f, 0.25f, 0.42f, 1.0f)
				: (bNodeHovered ? HoveredNodeColor : NodeColor));

		FSlateDrawElement::MakeBox(
			OutDrawElements, LayerId + 3, NodePaintGeo,
			White, ESlateDrawEffect::None, FillColor);

		// Strict per-node hardware clip zone so text can never escape its rectangle at any zoom.
		OutDrawElements.PushClip(FSlateClippingZone(NodePaintGeo));

		const float LeftPad = FFluxPrimeStateGraphGeometry::NodeLeftPadding;
		const float InnerGraphWidth = static_cast<float>(Node.Size.X) - LeftPad * 2.0f;
		const FString RawTitle = NodeTitle(Node.StateIndex);
		const FString DisplayTitle = FFluxPrimeStateGraphGeometry::TruncateWithEllipsis(
			RawTitle, InnerGraphWidth,
			[&TitleFont](const FString& Candidate) { return static_cast<float>(MeasureTextSafe(Candidate, TitleFont).X); });

		if (ZoomLOD == EFluxPrimeGraphZoomLOD::Full)
		{
			const FString RawSubtitle = NodeSubtitle(Node.StateIndex);
			const FString DisplaySubtitle = FFluxPrimeStateGraphGeometry::TruncateWithEllipsis(
				RawSubtitle, InnerGraphWidth,
				[&SubtitleFont](const FString& Candidate) { return static_cast<float>(MeasureTextSafe(Candidate, SubtitleFont).X); });

			FSlateDrawElement::MakeText(
				OutDrawElements, LayerId + 4,
				Geometry.ToPaintGeometry(
					FVector2f(InnerGraphWidth, 20.0f),
					FSlateLayoutTransform(Zoom, FVector2f(Local.X + LeftPad * Zoom, Local.Y + 8.0 * Zoom))),
				DisplayTitle, TitleFont, ESlateDrawEffect::None, NodeText);

			FSlateDrawElement::MakeText(
				OutDrawElements, LayerId + 4,
				Geometry.ToPaintGeometry(
					FVector2f(InnerGraphWidth, 18.0f),
					FSlateLayoutTransform(Zoom, FVector2f(Local.X + LeftPad * Zoom, Local.Y + 31.0 * Zoom))),
				DisplaySubtitle, SubtitleFont, ESlateDrawEffect::None, SubtleText);
		}
		else
		{
			// Compact (0.45..0.65) and Overview (<0.45): concise title centered vertically, subtitle hidden.
			const float TitleHeight = static_cast<float>(MeasureTextSafe(DisplayTitle, TitleFont).Y);
			const float CenteredY = FMath::Max(4.0f, (static_cast<float>(Node.Size.Y) - TitleHeight) * 0.5f);

			FSlateDrawElement::MakeText(
				OutDrawElements, LayerId + 4,
				Geometry.ToPaintGeometry(
					FVector2f(InnerGraphWidth, 22.0f),
					FSlateLayoutTransform(Zoom, FVector2f(Local.X + LeftPad * Zoom, Local.Y + CenteredY * Zoom))),
				DisplayTitle, TitleFont, ESlateDrawEffect::None, NodeText);
		}

		OutDrawElements.PopClip();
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
	return FFluxPrimeStateGraphGeometry::FormatNodeSubtitle(
		StateType ? StateType->GetName() : FString(), Transitions, Model->GetDomainName());
}

EVisibility SFluxPrimeStateGraphPanel::GetTransitionHeaderVisibility() const
{
	return (Model && SelectedState != INDEX_NONE && SelectedFragment != INDEX_NONE &&
		Model->GetTransition(SelectedState, SelectedFragment) != nullptr)
		? EVisibility::Visible
		: EVisibility::Collapsed;
}

EVisibility SFluxPrimeStateGraphPanel::GetEmptyFragmentNoticeVisibility() const
{
	if (!Model || SelectedState == INDEX_NONE || SelectedFragment == INDEX_NONE)
	{
		return EVisibility::Collapsed;
	}

	const FFluxPrimeTransitionFragment* Fragment = Model->GetTransition(SelectedState, SelectedFragment);
	if (!Fragment)
	{
		return EVisibility::Collapsed;
	}

	return Fragment->TransitionFragment.IsValid() ? EVisibility::Collapsed : EVisibility::Visible;
}

FText SFluxPrimeStateGraphPanel::GetTransitionHeaderText() const
{
	if (!Model || SelectedState == INDEX_NONE || SelectedFragment == INDEX_NONE)
	{
		return FText::GetEmpty();
	}

	const FFluxPrimeTransitionFragment* Fragment = Model->GetTransition(SelectedState, SelectedFragment);
	if (!Fragment) return FText::GetEmpty();

	const UScriptStruct* Condition = Fragment->TransitionFragment.GetScriptStruct();
	const FString ConditionLabel = Condition
		? FFluxPrimeStateGraphGeometry::FormatShortStructName(Condition->GetName(), Model->GetDomainName())
		: TEXT("none");

	return FText::FromString(FString::Printf(
		TEXT("#%d  %s -> %s  (%s)"),
		SelectedFragment,
		*ShortTag(Fragment->FromStateTag),
		*ShortTag(Fragment->ToStateTag),
		*ConditionLabel));
}

void SFluxPrimeStateGraphPanel::RebuildTransitionList()
{
	if (!TransitionList.IsValid()) return;
	TransitionList->ClearChildren();

	if (!Model || SelectedState == INDEX_NONE)
	{
		TransitionList->AddSlot().Padding(4.0f)
		[SNew(STextBlock).AutoWrapText(true).Text(LOCTEXT("PickState", "Select a state or click an edge to inspect outgoing arrows."))];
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
			Condition ? *FFluxPrimeStateGraphGeometry::FormatShortStructName(Condition->GetName(), Model->GetDomainName()) : TEXT("none"));

		TransitionList->AddSlot().Padding(2.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity_Lambda([Tint] { return Tint; })
			.Text(FText::FromString(Label))
			.OnClicked_Lambda([this, Index]
			{
				SelectEdge(FFluxPrimeGraphEdgeId{ SelectedState, Index });
				return FReply::Handled();
			})
		];
	}
}

void SFluxPrimeStateGraphPanel::RefreshInspector(const bool bForceRebind)
{
	if (!Inspector.IsValid()) return;
	if (!Model || !Model->GetIdentity())
	{
		LastBoundStructType = nullptr;
		LastBoundStructMemory = nullptr;
		Inspector->SetStructureData(nullptr);
		return;
	}

	const UScriptStruct* TargetStructType = nullptr;
	uint8* TargetMemory = nullptr;
	FText CustomName;

	if (SelectedFragment != INDEX_NONE && SelectedState != INDEX_NONE)
	{
		FInstancedStruct* Fragment = nullptr;
		if (FFluxPrimeBaseStateTransition* Wrapper = const_cast<FFluxPrimeBaseStateTransition*>(Model->GetTransitionWrapper(SelectedState)))
		{
#if WITH_EDITOR
			Fragment = Wrapper->GetMutableTransitionFragment(SelectedFragment);
#endif
		}

		// Bind directly to the inner transition condition UScriptStruct and live memory.
		// Binding TBaseStructure<FInstancedStruct>::Get() at root yields zero reflected UPROPERTY rows.
		if (Fragment && Fragment->IsValid() && Fragment->GetScriptStruct() && Fragment->GetMutableMemory())
		{
			TargetStructType = Fragment->GetScriptStruct();
			TargetMemory = Fragment->GetMutableMemory();
			CustomName = FText::FromString(
				FFluxPrimeStateGraphGeometry::FormatShortStructName(TargetStructType->GetName(), Model->GetDomainName()));
		}
		else
		{
			LastBoundStructType = nullptr;
			LastBoundStructMemory = nullptr;
			Inspector->SetStructureData(nullptr);
			return;
		}
	}
	else if (FFluxPrimeStateDataEditor* State = const_cast<FFluxPrimeStateDataEditor*>(Model->GetState(SelectedState)))
	{
		TargetStructType = FFluxPrimeStateDataEditor::StaticStruct();
		TargetMemory = reinterpret_cast<uint8*>(State);
		CustomName = LOCTEXT("StatePropertiesInspector", "State Properties");
	}

	if (!TargetStructType || !TargetMemory)
	{
		LastBoundStructType = nullptr;
		LastBoundStructMemory = nullptr;
		Inspector->SetStructureData(nullptr);
		return;
	}

	if (!bForceRebind && TargetStructType == LastBoundStructType && TargetMemory == LastBoundStructMemory)
	{
		return;
	}

	LastBoundStructType = TargetStructType;
	LastBoundStructMemory = TargetMemory;
	Inspector->SetCustomName(CustomName);
	Inspector->SetStructureData(MakeShared<FStructOnScope>(
		const_cast<UScriptStruct*>(TargetStructType), TargetMemory));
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
	if (!Model) return;

	if (IsPIE())
	{
		SetStatus(TEXT("State editing is disabled while Play In Editor is running."));
		return;
	}

	if (!SelectedNewStateTag.IsValid())
	{
		SetStatus(TEXT("Select a gameplay tag from the State tag picker before adding a state."));
		return;
	}

	const FGameplayTag StateTag = SelectedNewStateTag;
	FString Error;
	const int32 Index = Model->AddState(StateTag, StateType, Error);
	if (Index != INDEX_NONE)
	{
		SelectedNewStateTag = FGameplayTag();
		AutoArrange();
		SelectStateAt(Index);
		Refresh(/*bForceRebindInspector=*/true);
		if (ValidateCurrentGraph().IsEmpty())
		{
			SetStatus(FString::Printf(TEXT("Added state '%s'."), *ShortTag(StateTag)));
		}
		return;
	}

	SetStatus(Error);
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
	}
	Refresh(/*bForceRebindInspector=*/true);
}

void SFluxPrimeStateGraphPanel::RetypeSelected(const UScriptStruct* ConditionType)
{
	if (!Model || SelectedState == INDEX_NONE || SelectedFragment == INDEX_NONE) return;

	FString Error;
	Model->RetypeTransition(SelectedState, SelectedFragment, ConditionType, Error);
	SetStatus(Error.IsEmpty() ? TEXT("Condition changed.") : Error);
	Refresh(/*bForceRebindInspector=*/true);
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

	HoveredEdge = FFluxPrimeGraphEdgeId();
	SetStatus(Error.IsEmpty() ? TEXT("Deleted.") : Error);
	Refresh(/*bForceRebindInspector=*/true);
}

void SFluxPrimeStateGraphPanel::MoveSelected(int32 Offset)
{
	if (!Model || SelectedState == INDEX_NONE || SelectedFragment == INDEX_NONE) return;

	FString Error;
	if (Model->MoveTransitionPriority(SelectedState, SelectedFragment, Offset, Error))
	{
		SelectedFragment += Offset;
	}

	SetStatus(Error.IsEmpty() ? TEXT("Priority changed.") : Error);
	Refresh(/*bForceRebindInspector=*/true);
}

#undef LOCTEXT_NAMESPACE
