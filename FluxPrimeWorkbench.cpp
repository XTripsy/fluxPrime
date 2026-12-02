#include "Workbench/FluxPrimeWorkbench.h"
#include "Authoring/FluxPrimeAuthoringMenus.h"
#include "Workbench/FluxPrimeWorkbenchSession.h"
#include "Workbench/FluxPrimeStateGraphPanel.h"
#include "Settings/FluxPrimeWorkbenchUserSettings.h"
#include "Details/FluxPrimeDataConfigCustomization.h"
#include "Framework/Data/FluxPrimeDataStoreIdentity.h"
#include "Domains/Crowds/Data/FluxPrimeCrowdsIdentity.h"
#include "Domains/Crowds/Configurations/ManagerConfiguration.h"
#include "Domains/Crowds/Configurations/SystemsConfiguration.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "SDropTarget.h"
#include "Validation/FluxPrimeValidationService.h"
#include "Workbench/FluxPrimeOrderingService.h"
#include "Framework/Data/FluxPrimeBaseIdentity.h"
#include "Framework/Data/FluxPrimeEntityCatalogIdentity.h"
#include "Framework/Data/FluxPrimeStateIdentity.h"
#include "PropertyEditorModule.h"
#include "IDetailsView.h"
#include "Editor.h"
#include "EditorUndoClient.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/MessageDialog.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Text/STextBlock.h"
#include "Framework/Application/SlateApplication.h"

namespace FluxPrimeWorkbench
{
    static const FName TabName(TEXT("FluxPrimeWorkbench"));

    // Forward declarations
    class SWorkbench;
    class SFluxPrimeDockWell;
    class SFluxPrimeDockSpace;

    // ========================================================================
    // Panel Identifiers
    // ========================================================================

    namespace Panels
    {
        static const FName Configs(TEXT("FluxPrimeWorkbench.Configs"));
        static const FName Archetypes(TEXT("FluxPrimeWorkbench.Archetypes"));
        static const FName Inspector(TEXT("FluxPrimeWorkbench.IdentityInspector"));
        static const FName Graph(TEXT("FluxPrimeWorkbench.StateGraph"));
        static const FName Diagnostics(TEXT("FluxPrimeWorkbench.Diagnostics"));

        static const TArray<FName>& All()
        {
            static const TArray<FName> Ids = { Configs, Archetypes, Inspector, Graph, Diagnostics };
            return Ids;
        }

        static FText Title(const FName Id)
        {
            if (Id == Configs) return FText::FromString(TEXT("Workspace Configs"));
            if (Id == Archetypes) return FText::FromString(TEXT("Archetypes & Drafts"));
            if (Id == Inspector) return FText::FromString(TEXT("Identity & VAT"));
            if (Id == Graph) return FText::FromString(TEXT("State Machine Graph"));
            return FText::FromString(TEXT("Validator & Systems Order"));
        }

        static TSharedRef<SWidget> MakePanel(const FName Id, TWeakPtr<SWorkbench> WeakWorkbench);
    }

    // ========================================================================
    // Dock Node Serialization (stored in EditorPerProjectUserSettings)
    // ========================================================================

    enum class EDockNodeType : uint8
    {
        Split,
        LeafWell
    };

    /** Serializable dock layout node */
    struct FFluxPrimeDockNode : public TSharedFromThis<FFluxPrimeDockNode>
    {
        EDockNodeType NodeType = EDockNodeType::LeafWell;

        // Split node fields
        EOrientation SplitOrientation = Orient_Horizontal;
        float SplitRatio = 0.5f; // clamped 0.1..0.9
        TSharedPtr<FFluxPrimeDockNode> FirstChild;
        TSharedPtr<FFluxPrimeDockNode> SecondChild;

        // Leaf well fields
        TArray<FName> PanelIds;      // Stacked tabs in this well
        FName ActivePanelId = NAME_None;

        FFluxPrimeDockNode() = default;

        static TSharedPtr<FFluxPrimeDockNode> CreateSplit(EOrientation InOrientation, float InRatio,
            TSharedPtr<FFluxPrimeDockNode> InFirst, TSharedPtr<FFluxPrimeDockNode> InSecond)
        {
            TSharedPtr<FFluxPrimeDockNode> Node = MakeShared<FFluxPrimeDockNode>();
            Node->NodeType = EDockNodeType::Split;
            Node->SplitOrientation = InOrientation;
            Node->SplitRatio = FMath::Clamp(InRatio, 0.1f, 0.9f);
            Node->FirstChild = MoveTemp(InFirst);
            Node->SecondChild = MoveTemp(InSecond);
            return Node;
        }

        static TSharedPtr<FFluxPrimeDockNode> CreateLeafWell(const TArray<FName>& InPanelIds, FName InActiveId = NAME_None)
        {
            TSharedPtr<FFluxPrimeDockNode> Node = MakeShared<FFluxPrimeDockNode>();
            Node->NodeType = EDockNodeType::LeafWell;
            Node->PanelIds = InPanelIds;
            Node->ActivePanelId = InActiveId.IsNone() && InPanelIds.Num() > 0 ? InPanelIds[0] : InActiveId;
            return Node;
        }

        // Serialization to JSON
        TSharedRef<FJsonObject> ToJson() const
        {
            TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
            Obj->SetStringField(TEXT("Type"), NodeType == EDockNodeType::Split ? TEXT("Split") : TEXT("LeafWell"));

            if (NodeType == EDockNodeType::Split)
            {
                Obj->SetStringField(TEXT("Orientation"), SplitOrientation == Orient_Horizontal ? TEXT("Horizontal") : TEXT("Vertical"));
                Obj->SetNumberField(TEXT("SplitRatio"), SplitRatio);
                if (FirstChild.IsValid()) Obj->SetObjectField(TEXT("FirstChild"), FirstChild->ToJson());
                if (SecondChild.IsValid()) Obj->SetObjectField(TEXT("SecondChild"), SecondChild->ToJson());
            }
            else
            {
                TArray<TSharedPtr<FJsonValue>> PanelArray;
                for (const FName& PanelId : PanelIds)
                {
                    PanelArray.Add(MakeShared<FJsonValueString>(PanelId.ToString()));
                }
                Obj->SetArrayField(TEXT("PanelIds"), PanelArray);
                if (!ActivePanelId.IsNone())
                {
                    Obj->SetStringField(TEXT("ActivePanelId"), ActivePanelId.ToString());
                }
            }
            return Obj;
        }

        // Deserialization from JSON
        static TSharedPtr<FFluxPrimeDockNode> FromJson(const TSharedPtr<FJsonObject>& Obj)
        {
            if (!Obj.IsValid()) return CreateLeafWell({});

            TSharedPtr<FFluxPrimeDockNode> Node = MakeShared<FFluxPrimeDockNode>();
            FString TypeStr;
            if (Obj->TryGetStringField(TEXT("Type"), TypeStr))
            {
                Node->NodeType = (TypeStr == TEXT("Split")) ? EDockNodeType::Split : EDockNodeType::LeafWell;
            }

            if (Node->NodeType == EDockNodeType::Split)
            {
                FString OrientStr;
                if (Obj->TryGetStringField(TEXT("Orientation"), OrientStr))
                {
                    Node->SplitOrientation = (OrientStr == TEXT("Horizontal")) ? Orient_Horizontal : Orient_Vertical;
                }
                Node->SplitRatio = FMath::Clamp(Obj->GetNumberField(TEXT("SplitRatio")), 0.1f, 0.9f);

                TSharedPtr<FJsonObject> FirstObj = Obj->GetObjectField(TEXT("FirstChild"));
                if (FirstObj.IsValid())
                {
                    Node->FirstChild = FromJson(FirstObj);
                }
                TSharedPtr<FJsonObject> SecondObj = Obj->GetObjectField(TEXT("SecondChild"));
                if (SecondObj.IsValid())
                {
                    Node->SecondChild = FromJson(SecondObj);
                }
            }
            else
            {
                const TArray<TSharedPtr<FJsonValue>>* PanelArray = nullptr;
                if (Obj->TryGetArrayField(TEXT("PanelIds"), PanelArray) && PanelArray)
                {
                    for (const TSharedPtr<FJsonValue>& Val : *PanelArray)
                    {
                        if (Val.IsValid() && Val->Type == EJson::String)
                        {
                            Node->PanelIds.Add(FName(Val->AsString()));
                        }
                    }
                }
                FString ActiveStr;
                if (Obj->TryGetStringField(TEXT("ActivePanelId"), ActiveStr))
                {
                    Node->ActivePanelId = FName(ActiveStr);
                }
                if (Node->ActivePanelId.IsNone() && Node->PanelIds.Num() > 0)
                {
                    Node->ActivePanelId = Node->PanelIds[0];
                }
            }
            return Node;
        }

        // Collect all panel IDs in this subtree
        void CollectAllPanelIds(TArray<FName>& OutIds) const
        {
            if (NodeType == EDockNodeType::LeafWell)
            {
                OutIds.Append(PanelIds);
            }
            else
            {
                if (FirstChild.IsValid()) FirstChild->CollectAllPanelIds(OutIds);
                if (SecondChild.IsValid()) SecondChild->CollectAllPanelIds(OutIds);
            }
        }

        // Find the leaf well containing a panel ID
        TSharedPtr<FFluxPrimeDockNode> FindLeafWellContaining(FName PanelId)
        {
            if (NodeType == EDockNodeType::LeafWell)
            {
                if (PanelIds.Contains(PanelId)) return AsShared();
                return nullptr;
            }
            if (FirstChild.IsValid())
            {
                if (auto Found = FirstChild->FindLeafWellContaining(PanelId)) return Found;
            }
            if (SecondChild.IsValid())
            {
                if (auto Found = SecondChild->FindLeafWellContaining(PanelId)) return Found;
            }
            return nullptr;
        }

        // Remove a panel ID from this subtree, return true if removed
        bool RemovePanelId(FName PanelId)
        {
            if (NodeType == EDockNodeType::LeafWell)
            {
                const int32 Removed = PanelIds.Remove(PanelId);
                if (Removed > 0)
                {
                    if (ActivePanelId == PanelId)
                    {
                        ActivePanelId = PanelIds.Num() > 0 ? PanelIds[0] : NAME_None;
                    }
                    return true;
                }
                return false;
            }
            bool bRemoved = false;
            if (FirstChild.IsValid()) bRemoved |= FirstChild->RemovePanelId(PanelId);
            if (SecondChild.IsValid()) bRemoved |= SecondChild->RemovePanelId(PanelId);
            return bRemoved;
        }

        // Check if this subtree has any panels
        bool HasAnyPanels() const
        {
            if (NodeType == EDockNodeType::LeafWell)
            {
                return PanelIds.Num() > 0;
            }
            return (FirstChild.IsValid() && FirstChild->HasAnyPanels()) ||
                   (SecondChild.IsValid() && SecondChild->HasAnyPanels());
        }

        // Prune empty leaf wells, collapsing split branches
        TSharedPtr<FFluxPrimeDockNode> PruneEmpty()
        {
            if (NodeType == EDockNodeType::LeafWell)
            {
                return PanelIds.Num() > 0 ? AsShared() : TSharedPtr<FFluxPrimeDockNode>();
            }

            TSharedPtr<FFluxPrimeDockNode> PrunedFirst = FirstChild.IsValid() ? FirstChild->PruneEmpty() : nullptr;
            TSharedPtr<FFluxPrimeDockNode> PrunedSecond = SecondChild.IsValid() ? SecondChild->PruneEmpty() : nullptr;

            if (!PrunedFirst && !PrunedSecond) return nullptr;
            if (!PrunedFirst) return PrunedSecond;
            if (!PrunedSecond) return PrunedFirst;

            FirstChild = PrunedFirst;
            SecondChild = PrunedSecond;
            return AsShared();
        }
    };

    // ========================================================================
    // Custom Drag-Drop Operation for Internal Docking
    // ========================================================================

    class FFluxPrimeDockDragDropOp : public FDragDropOperation
    {
    public:
        DRAG_DROP_OPERATOR_TYPE(FFluxPrimeDockDragDropOp, FDragDropOperation)

        static TSharedRef<FFluxPrimeDockDragDropOp> New(FName InPanelId, TWeakPtr<SFluxPrimeDockWell> InSourceWell)
        {
            TSharedRef<FFluxPrimeDockDragDropOp> Op = MakeShared<FFluxPrimeDockDragDropOp>();
            Op->PanelId = InPanelId;
            Op->SourceWell = InSourceWell;
            Op->Construct();
            return Op;
        }

        FName PanelId = NAME_None;
        TWeakPtr<SFluxPrimeDockWell> SourceWell;

        virtual TSharedPtr<SWidget> GetDefaultDecorator() const override
        {
            return SNew(SBorder)
                .BorderImage(FAppStyle::GetBrush("Menu.Background"))
                .Padding(8.0f)
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(TEXT("Moving panel...")))
                ];
        }
    };

    // ========================================================================
    // Dock Well Widget (Tab Strip + Widget Switcher)
    // ========================================================================

    DECLARE_DELEGATE_RetVal_OneParam(FReply, FOnPanelCloseRequested, FName);
DECLARE_DELEGATE_RetVal_OneParam(TSharedRef<SWidget>, FOnCreatePanel, FName);
DECLARE_DELEGATE_RetVal_OneParam(FReply, FOnTabDragDetected, FName);

    // ========================================================================
    // Custom Tab Button Widget (handles click activation and drag detection)
    // ========================================================================

    class SFluxPrimeTabButton : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SFluxPrimeTabButton) {}
            SLATE_ARGUMENT(FName, PanelId)
            SLATE_ARGUMENT(FText, Title)
            SLATE_ARGUMENT(bool, bIsActive)
            SLATE_ARGUMENT(bool, bIsLayoutLocked)
            SLATE_ARGUMENT(const FButtonStyle*, ButtonStyle)
            SLATE_EVENT(FSimpleDelegate, OnActivateTab)
            SLATE_EVENT(FOnPanelCloseRequested, OnCloseTab)
            SLATE_EVENT(FOnTabDragDetected, OnDragDetected)
        SLATE_END_ARGS()

        void Construct(const FArguments& Args)
        {
            PanelId = Args._PanelId;
            Title = Args._Title;
            bIsActive = Args._bIsActive;
            bIsLayoutLocked = Args._bIsLayoutLocked;
            ButtonStyle = Args._ButtonStyle;
            OnActivateTabCallback = Args._OnActivateTab;
            OnCloseTabCallback = Args._OnCloseTab;
            OnDragDetectedCallback = Args._OnDragDetected;

            ChildSlot
            [
                SNew(SBorder)
                .BorderImage(ButtonStyle ? &ButtonStyle->Normal : nullptr)
                .Padding(FMargin(8.0f, 4.0f))
                .OnMouseButtonDown(this, &SFluxPrimeTabButton::OnMouseButtonDown)
                [
                    SNew(SHorizontalBox)
                    // Tab title (fills available space)
                    + SHorizontalBox::Slot().FillWidth(1.0f)
                    [
                        SNew(STextBlock)
                        .Text(Title)
                        .TextStyle(FAppStyle::Get(), "Docking.Tab.Text")
                    ]
                    // Close button (only when unlocked)
                    + SHorizontalBox::Slot().AutoWidth().Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
                    [
                        SNew(SButton)
                        .Visibility(bIsLayoutLocked ? EVisibility::Collapsed : EVisibility::Visible)
                        .ButtonStyle(FAppStyle::Get(), "Docking.Tab.CloseButton")
                        .ContentPadding(FMargin(4.0f, 2.0f))
                        .OnClicked_Lambda([this]()
                        {
                            if (OnCloseTabCallback.IsBound())
                            {
                                OnCloseTabCallback.Execute(PanelId);
                            }
                            return FReply::Handled();
                        })
                        [
                            SNew(STextBlock).Text(FText::FromString(TEXT("Ã—")))
                        ]
                    ]
                ]
            ];
        }

        virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
        {
            if (Event.GetEffectingButton() == EKeys::LeftMouseButton)
            {
                // Activate tab immediately on left-click
                if (OnActivateTabCallback.IsBound())
                {
                    OnActivateTabCallback.Execute();
                }

                // If layout is not locked, initiate drag detection
                if (!bIsLayoutLocked)
                {
                    return FReply::Handled().DetectDrag(SharedThis(this), EKeys::LeftMouseButton);
                }
                return FReply::Handled();
            }
            return FReply::Unhandled();
        }

        virtual void OnDragDetected(const FGeometry& Geometry, const FPointerEvent& Event, FReply& OutReply)
        {
            if (!bIsLayoutLocked && OnDragDetectedCallback.IsBound())
            {
                OutReply = OnDragDetectedCallback.Execute(PanelId);
            }
        }

    private:
        FName PanelId;
        FText Title;
        bool bIsActive = false;
        bool bIsLayoutLocked = false;
        const FButtonStyle* ButtonStyle = nullptr;
        FSimpleDelegate OnActivateTabCallback;
        FOnPanelCloseRequested OnCloseTabCallback;
        FOnTabDragDetected OnDragDetectedCallback;
    };

    // ========================================================================
    // Dock Well Widget (Tab Strip + Content Area)
    // ========================================================================

    class SFluxPrimeDockWell : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SFluxPrimeDockWell) {}
            SLATE_ARGUMENT(TWeakPtr<SWorkbench>, Workbench)
            SLATE_ARGUMENT(TSharedPtr<FFluxPrimeDockNode>, DockNode)
            SLATE_EVENT(FOnPanelCloseRequested, OnCloseTab)
            SLATE_EVENT(FOnCreatePanel, OnCreatePanel)
        SLATE_END_ARGS()

        void Construct(const FArguments& Args)
        {
            WeakWorkbench = Args._Workbench;
            DockNode = Args._DockNode;
            OnCloseTabCallback = Args._OnCloseTab;
            OnCreatePanelCallback = Args._OnCreatePanel;
            DropZonePreview = EDropZone::None;

            ChildSlot
            [
                SNew(SOverlay)
                // Main content
                + SOverlay::Slot()
                [
                    SNew(SVerticalBox)
                    // Tab strip at top
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SAssignNew(TabStripBox, SHorizontalBox)
                    ]
                    // Content area (SBox for active panel) below
                    + SVerticalBox::Slot().FillHeight(1.0f)
                    [
                        SAssignNew(ContentBox, SBox)
                    ]
                ]
                // Drop zone preview overlay
                + SOverlay::Slot()
                [
                    SAssignNew(DropPreviewBorder, SBorder)
                    .Visibility(EVisibility::Collapsed)
                    .BorderImage(FAppStyle::GetBrush("Menu.Background"))
                    .BorderBackgroundColor(FLinearColor(0.0f, 0.5f, 1.0f, 0.3f))
                    .Padding(0.0f)
                ]
            ];

            RebuildTabStrip();
        }

        void RebuildTabStrip()
        {
            if (!DockNode.IsValid() || DockNode->NodeType != EDockNodeType::LeafWell) return;

            TabStripBox->ClearChildren();

            // Add tab buttons
            for (const FName& PanelId : DockNode->PanelIds)
            {
                const bool bIsActive = (PanelId == DockNode->ActivePanelId);
                const FText TabTitle = Panels::Title(PanelId);

                // Add tab button
                TabStripBox->AddSlot()
                .AutoWidth()
                .Padding(FMargin(2.0f, 0.0f, 0.0f, 0.0f))
                [
                    MakeTabButton(PanelId, TabTitle, bIsActive)
                ];
            }

            // Update active panel content
            UpdateActiveContent();
        }

        void UpdateActiveContent()
        {
            if (!DockNode.IsValid() || DockNode->PanelIds.Num() == 0)
            {
                ContentBox->SetContent(SNew(SBox));
                return;
            }

            // Find active panel index
            int32 ActiveIndex = DockNode->PanelIds.IndexOfByPredicate([this](const FName& Id) { return Id == DockNode->ActivePanelId; });
            if (ActiveIndex == INDEX_NONE)
            {
                ActiveIndex = 0;
                DockNode->ActivePanelId = DockNode->PanelIds[0];
            }

            // Create and set active panel content via callback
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

        // Drop zone enum for visual preview
        enum class EDropZone : uint8
        {
            None,
            Left,
            Right,
            Top,
            Bottom,
            Center
        };

        // Called by drag-drop system to check if drop is allowed and show preview
        virtual FReply OnDragOver(const FGeometry& Geometry, const FDragDropEvent& Event) override
        {
            if (IsLayoutLocked()) return FReply::Unhandled();

            if (Event.GetOperationAs<FFluxPrimeDockDragDropOp>())
            {
                const FVector2D LocalPos = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
                const FVector2D Size = Geometry.GetLocalSize();

                EDropZone NewZone = ComputeDropZone(LocalPos, Size);
                
                if (NewZone != DropZonePreview)
                {
                    DropZonePreview = NewZone;
                    UpdateDropPreview(Geometry);
                }
                return FReply::Handled();
            }
            return FReply::Unhandled();
        }

        virtual void OnDragLeave(const FDragDropEvent& Event) override
        {
            DropZonePreview = EDropZone::None;
            if (DropPreviewBorder.IsValid())
            {
                DropPreviewBorder->SetVisibility(EVisibility::Collapsed);
            }
        }

        virtual FReply OnDrop(const FGeometry& Geometry, const FDragDropEvent& Event) override
        {
            if (IsLayoutLocked()) return FReply::Unhandled();

            DropZonePreview = EDropZone::None;
            if (DropPreviewBorder.IsValid())
            {
                DropPreviewBorder->SetVisibility(EVisibility::Collapsed);
            }

            if (auto DragOp = Event.GetOperationAs<FFluxPrimeDockDragDropOp>())
            {
                if (auto Workbench = FindWorkbench())
                {
                    return Workbench->HandleDockDrop(SharedThis(this), Geometry, Event, DragOp);
                }
            }
            return FReply::Unhandled();
        }

        TSharedPtr<SWorkbench> FindWorkbench()
        {
            return WeakWorkbench.Pin();
        }

    private:
        TWeakPtr<SWorkbench> WeakWorkbench;

        EDropZone ComputeDropZone(const FVector2D& LocalPos, const FVector2D& Size)
        {
            const float LeftThreshold = Size.X * 0.25f;
            const float RightThreshold = Size.X * 0.75f;
            const float TopThreshold = Size.Y * 0.25f;
            const float BottomThreshold = Size.Y * 0.75f;

            if (LocalPos.X < LeftThreshold) return EDropZone::Left;
            if (LocalPos.X > RightThreshold) return EDropZone::Right;
            if (LocalPos.Y < TopThreshold) return EDropZone::Top;
            if (LocalPos.Y > BottomThreshold) return EDropZone::Bottom;
            return EDropZone::Center;
        }

        void UpdateDropPreview(const FGeometry& Geometry)
        {
            if (!DropPreviewBorder.IsValid()) return;

            if (DropZonePreview == EDropZone::None)
            {
                DropPreviewBorder->SetVisibility(EVisibility::Collapsed);
                return;
            }

            DropPreviewBorder->SetVisibility(EVisibility::Visible);
            const FVector2D Size = Geometry.GetLocalSize();

            FMargin Padding;
            switch (DropZonePreview)
            {
                case EDropZone::Left:
                    Padding = FMargin(0.0f, 0.0f, Size.X * 0.75f, 0.0f);
                    break;
                case EDropZone::Right:
                    Padding = FMargin(Size.X * 0.25f, 0.0f, 0.0f, 0.0f);
                    break;
                case EDropZone::Top:
                    Padding = FMargin(0.0f, 0.0f, 0.0f, Size.Y * 0.75f);
                    break;
                case EDropZone::Bottom:
                    Padding = FMargin(0.0f, Size.Y * 0.25f, 0.0f, 0.0f);
                    break;
                case EDropZone::Center:
                    Padding = FMargin(0.0f);
                    break;
                default:
                    Padding = FMargin(0.0f);
            }
            DropPreviewBorder->SetPadding(Padding);
        }

        static bool IsLayoutLocked()
        {
            return GetDefault<UFluxPrimeWorkbenchUserSettings>()->bIsLayoutLocked;
        }

    public:
        TSharedPtr<FFluxPrimeDockNode> GetDockNode() const { return DockNode; }

    private:
        TSharedPtr<FFluxPrimeDockNode> DockNode;
        TSharedPtr<SHorizontalBox> TabStripBox;
        TSharedPtr<SBox> ContentBox;
        TSharedPtr<SBorder> DropPreviewBorder;
        FOnPanelCloseRequested OnCloseTabCallback;
        FOnCreatePanel OnCreatePanelCallback;
        EDropZone DropZonePreview = EDropZone::None;
    };

    // ========================================================================
    // Dock Space Widget (Recursive Splitter Tree Builder)
    // ========================================================================

    class SFluxPrimeDockSpace : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SFluxPrimeDockSpace) {}
            SLATE_ARGUMENT(TWeakPtr<SWorkbench>, Workbench)
            SLATE_ARGUMENT(TSharedPtr<FFluxPrimeDockNode>, RootNode)
        SLATE_END_ARGS()

        void Construct(const FArguments& Args)
        {
            WeakWorkbench = Args._Workbench;
            RootNode = Args._RootNode;
            RebuildDockTree();
        }

        void RebuildDockTree()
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

        void SetRootNode(const TSharedPtr<FFluxPrimeDockNode>& InRootNode)
        {
            RootNode = InRootNode;
            RebuildDockTree();
        }

        TSharedRef<SWidget> BuildWidgetFromNode(const TSharedPtr<FFluxPrimeDockNode>& Node)
        {
            if (!Node.IsValid())
            {
                return SNew(SBox);
            }

            if (Node->NodeType == EDockNodeType::LeafWell)
            {
                return SNew(SFluxPrimeDockWell)
                    .Workbench(WeakWorkbench)
                    .DockNode(Node)
                    .OnCloseTab(this, &SFluxPrimeDockSpace::OnCloseTab)
                    .OnCreatePanel(this, &SFluxPrimeDockSpace::OnCreatePanel);
            }
            else // Split
            {
                TSharedRef<SSplitter> Splitter = SNew(SSplitter)
                    .Orientation(Node->SplitOrientation);

                if (Node->FirstChild.IsValid())
                {
                    Splitter->AddSlot(Node->SplitRatio)[BuildWidgetFromNode(Node->FirstChild)];
                }
                if (Node->SecondChild.IsValid())
                {
                    Splitter->AddSlot(1.0f - Node->SplitRatio)[BuildWidgetFromNode(Node->SecondChild)];
                }

                return Splitter;
            }
        }

        FReply OnCloseTab(FName PanelId); // Implemented after SWorkbench definition
        TSharedRef<SWidget> OnCreatePanel(FName PanelId); // Implemented after SWorkbench definition

    private:
        TWeakPtr<SWorkbench> WeakWorkbench;
        TSharedPtr<FFluxPrimeDockNode> RootNode;
    };

    // ========================================================================
    // Workbench Widget (Main Container)
    // ========================================================================

    class SWorkbench : public SCompoundWidget, public FEditorUndoClient
    {
    public:
        SLATE_BEGIN_ARGS(SWorkbench) {}
            SLATE_ARGUMENT(TSharedPtr<SDockTab>, OwnerTab)
        SLATE_END_ARGS()

        // Drop zone enum for panel dragging
        enum class EDropZone : uint8
        {
            Left,
            Right,
            Top,
            Bottom,
            Center
        };

        void Construct(const FArguments& Args)
        {
            Session = MakeShared<FFluxPrimeWorkbenchSession>();
            TWeakPtr<FFluxPrimeWorkbenchSession> WeakSession = Session;

            FDetailsViewArgs DetailsArgs;
            DetailsArgs.bAllowSearch = true;
            Details = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")).CreateDetailView(DetailsArgs);
            VATDetails = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")).CreateDetailView(DetailsArgs);
            for (const auto& View : { Details, VATDetails })
            {
                View->RegisterInstancedCustomPropertyTypeLayout(FFluxPrimeDataConfig::StaticStruct()->GetFName(),
                    FOnGetPropertyTypeCustomizationInstance::CreateLambda([WeakSession]
                    {
                        return FFluxPrimeDataConfigCustomization::MakeInstance(WeakSession);
                    }));
                View->SetIsPropertyEditingEnabledDelegate(FIsPropertyEditingEnabled::CreateLambda([] { return !IsPIE(); }));
            }
            Session->OnSessionChanged.AddSP(this, &SWorkbench::RefreshSessionDetails);

            OwnerTab = Args._OwnerTab;

            // Load or create default dock layout
            RootDockNode = LoadOrCreateDefaultLayout();

            // Build UI
            ChildSlot
            [
                SNew(SVerticalBox)
                // Toolbar
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("Refresh validation"))).OnClicked_Lambda([this] { Refresh(); return FReply::Handled(); })]
                    + SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("Preview auto-sort"))).IsEnabled_Lambda([] { return !IsPIE(); }).OnClicked_Lambda([this] { PreviewSystems(); return FReply::Handled(); })]
                    + SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("Apply auto-sort"))).IsEnabled_Lambda([this] { return !IsPIE() && SystemPreview.bSucceeded; }).OnClicked_Lambda([this] { ApplySystems(); return FReply::Handled(); })]
                    + SHorizontalBox::Slot().AutoWidth()[SNew(SComboButton)
                        .ButtonContent()[SNew(STextBlock).Text(FText::FromString(TEXT("Panels")))]
                        .OnGetMenuContent(this, &SWorkbench::MakePanelsMenu)]
                    + SHorizontalBox::Slot().AutoWidth()[SNew(SButton)
                        .Text_Lambda([this] { return FText::FromString(IsLayoutLocked() ? TEXT("Layout Locked") : TEXT("Layout Unlocked")); })
                        .ToolTipText(FText::FromString(TEXT("Locked keeps the dock structure frozen and hides panel close buttons. Splitters stay live.")))
                        .OnClicked_Lambda([this] { ToggleLayoutLock(); return FReply::Handled(); })]
                ]
                // Status
                + SVerticalBox::Slot().AutoHeight()[SAssignNew(Status, STextBlock).AutoWrapText(true)]
                // Dock Space (fills remaining space)
                + SVerticalBox::Slot().FillHeight(1.0f)
                [
                    SAssignNew(DockSpace, SFluxPrimeDockSpace)
                    .Workbench(SharedThis(this))
                    .RootNode(RootDockNode)
                ]
            ];

            Refresh();
            if (GEditor) GEditor->RegisterForUndo(this);
            ChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda(
                [this](UObject* Object, FPropertyChangedEvent&)
                {
                    if (IsSessionRelevant(Object)) bStale = true;
                });
        }

        virtual ~SWorkbench() override
        {
            FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ChangedHandle);
            if (GEditor) GEditor->UnregisterForUndo(this);
        }

        virtual void PostUndo(bool) override { bStale = true; }
        virtual void PostRedo(bool) override { bStale = true; }

        virtual void Tick(const FGeometry& Geometry, double Time, float Delta) override
        {
            SCompoundWidget::Tick(Geometry, Time, Delta);
            if (bStale && GetVisibility().IsVisible() && Time - LastRefresh > 0.25)
            {
                bStale = false;
                LastRefresh = Time;
                Status->SetText(FText::FromString(TEXT("Checking...")));
                Refresh();
                if (Session->ActiveSelectedIdentity.IsValid()) SelectIdentity(Session->ActiveSelectedIdentity.Get());
            }
        }

        // Close a panel by ID
        void ClosePanel(FName PanelId)
        {
            if (!RootDockNode.IsValid()) return;

            RootDockNode->RemovePanelId(PanelId);
            RootDockNode = RootDockNode->PruneEmpty();

            if (!RootDockNode.IsValid())
            {
                RootDockNode = FFluxPrimeDockNode::CreateLeafWell({});
            }

            SaveLayout();
            RebuildDockSpace();
        }

        // Add a panel to the dock layout (find best existing well or create new)
        void AddPanel(FName PanelId)
        {
            if (!RootDockNode.IsValid())
            {
                RootDockNode = FFluxPrimeDockNode::CreateLeafWell({ PanelId }, PanelId);
            }
            else
            {
                // Try to find a well that already has this panel (shouldn't happen for closed panels)
                if (auto ExistingWell = RootDockNode->FindLeafWellContaining(PanelId))
                {
                    if (!ExistingWell->PanelIds.Contains(PanelId))
                    {
                        ExistingWell->PanelIds.Add(PanelId);
                        ExistingWell->ActivePanelId = PanelId;
                    }
                }
                else
                {
                    // Add to the first leaf well, or create new well if none exist
                    if (auto FirstWell = FindFirstLeafWell(RootDockNode))
                    {
                        FirstWell->PanelIds.Add(PanelId);
                        FirstWell->ActivePanelId = PanelId;
                    }
                    else
                    {
                        RootDockNode = FFluxPrimeDockNode::CreateLeafWell({ PanelId }, PanelId);
                    }
                }
            }

            SaveLayout();
            RebuildDockSpace();
        }

        // Reset to default layout
        void ResetLayout()
        {
            RootDockNode = CreateDefaultLayout();
            SaveLayout();
            RebuildDockSpace();
        }

        // Toggle layout lock
        void ToggleLayoutLock()
        {
            UFluxPrimeWorkbenchUserSettings* Settings = GetMutableDefault<UFluxPrimeWorkbenchUserSettings>();
            Settings->bIsLayoutLocked = !Settings->bIsLayoutLocked;
            Settings->SaveConfig();

            // Rebuild to show/hide close buttons
            RebuildDockSpace();
        }

        // Handle drop between dock wells
        FReply HandleDockDrop(TSharedPtr<SFluxPrimeDockWell> TargetWell, const FGeometry& Geometry, const FDragDropEvent& Event, TSharedPtr<FFluxPrimeDockDragDropOp> DragOp)
        {
            if (!RootDockNode.IsValid() || !DragOp.IsValid() || DragOp->PanelId.IsNone()) return FReply::Unhandled();

            if (IsLayoutLocked()) return FReply::Unhandled();

            // Find target leaf node
            FFluxPrimeDockNodePtr TargetNode = TargetWell->GetDockNode();
            if (!TargetNode.IsValid() || TargetNode->NodeType != EDockNodeType::LeafWell) return FReply::Unhandled();

            // Get local cursor position to determine drop zone
            const FVector2D LocalPos = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
            const FVector2D Size = Geometry.GetLocalSize();
            const float LeftThreshold = Size.X * 0.25f;
            const float RightThreshold = Size.X * 0.75f;
            const float TopThreshold = Size.Y * 0.25f;
            const float BottomThreshold = Size.Y * 0.75f;

            EDropZone DropZone = EDropZone::Center;
            if (LocalPos.X < LeftThreshold) DropZone = EDropZone::Left;
            else if (LocalPos.X > RightThreshold) DropZone = EDropZone::Right;
            else if (LocalPos.Y < TopThreshold) DropZone = EDropZone::Top;
            else if (LocalPos.Y > BottomThreshold) DropZone = EDropZone::Bottom;

            FName DraggedPanelId = DragOp->PanelId;

            // Find source well
            FFluxPrimeDockNodePtr SourceNode = RootDockNode->FindLeafWellContaining(DraggedPanelId);
            TSharedPtr<SFluxPrimeDockWell> SourceWellPtr = DragOp->SourceWell.Pin();

            // Check if this is a same-well drag (same dock node)
            bool bSameWell = (SourceNode == TargetNode);

            // For same-well drags with multiple tabs, allow splitting on edges
            // For cross-well drags, allow all operations
            if (bSameWell)
            {
                // Same well: only allow edge drops (Left/Right/Top/Bottom) if >= 2 tabs
                // Center drops just reorder (handled below)
                if (DropZone != EDropZone::Center && SourceNode.IsValid() && SourceNode->PanelIds.Num() < 2)
                {
                    return FReply::Unhandled(); // Can't split a single tab on itself
                }
            }

            // Remove panel from source well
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
                // Re-find target node after potential pruning
                TargetNode = RootDockNode->FindLeafWellContaining(TargetNode->PanelIds.Num() > 0 ? TargetNode->PanelIds[0] : NAME_None);
                if (!TargetNode.IsValid())
                {
                    // Target was pruned, find first well
                    TargetNode = FindFirstLeafWell(RootDockNode);
                }

                if (TargetNode.IsValid())
                {
                    switch (DropZone)
                    {
                        case EDropZone::Center:
                            if (bSameWell)
                            {
                                // Same well: move tab to end (or could insert at specific index)
                                if (!TargetNode->PanelIds.Contains(DraggedPanelId))
                                {
                                    TargetNode->PanelIds.Add(DraggedPanelId);
                                }
                            }
                            else
                            {
                                // Different well: add to tab stack
                                if (!TargetNode->PanelIds.Contains(DraggedPanelId))
                                {
                                    TargetNode->PanelIds.Add(DraggedPanelId);
                                }
                            }
                            TargetNode->ActivePanelId = DraggedPanelId;
                            break;

                        case EDropZone::Left:
                        case EDropZone::Right:
                        case EDropZone::Top:
                        case EDropZone::Bottom:
                            // Split the target well (works for both same-well and cross-well)
                            SplitWell(TargetNode, DraggedPanelId, DropZone);
                            break;
                    }
                }
            }

            SaveLayout();
            RebuildDockSpace();
            return FReply::Handled();
        }

    private:
        using FFluxPrimeDockNodePtr = TSharedPtr<FFluxPrimeDockNode>;

        static bool IsPIE() { return GEditor && GEditor->PlayWorld; }

        static bool IsLayoutLocked()
        {
            return GetDefault<UFluxPrimeWorkbenchUserSettings>()->bIsLayoutLocked;
        }

        // Find first leaf well in tree
        FFluxPrimeDockNodePtr FindFirstLeafWell(const FFluxPrimeDockNodePtr& Node)
        {
            if (!Node.IsValid()) return nullptr;
            if (Node->NodeType == EDockNodeType::LeafWell) return Node;
            if (auto First = FindFirstLeafWell(Node->FirstChild)) return First;
            return FindFirstLeafWell(Node->SecondChild);
        }

        // Split a leaf well in the specified direction
        void SplitWell(FFluxPrimeDockNodePtr& TargetNode, FName NewPanelId, EDropZone Zone) // EDropZone is class-level enum
        {
            if (!TargetNode.IsValid() || TargetNode->NodeType != EDockNodeType::LeafWell) return;

            // Create new leaf well for the dragged panel
            FFluxPrimeDockNodePtr NewLeaf = FFluxPrimeDockNode::CreateLeafWell({ NewPanelId }, NewPanelId);

            // Create split node
            EOrientation SplitOrientation = (Zone == EDropZone::Left || Zone == EDropZone::Right) ? Orient_Horizontal : Orient_Vertical;
            float Ratio = 0.5f;

            FFluxPrimeDockNodePtr NewSplit;
            if (Zone == EDropZone::Left || Zone == EDropZone::Top)
            {
                // New panel on left/top
                NewSplit = FFluxPrimeDockNode::CreateSplit(SplitOrientation, Ratio, NewLeaf, TargetNode);
            }
            else
            {
                // New panel on right/bottom
                NewSplit = FFluxPrimeDockNode::CreateSplit(SplitOrientation, Ratio, TargetNode, NewLeaf);
            }

            // Replace target node in tree with new split
            ReplaceNodeInTree(RootDockNode, TargetNode, NewSplit);
            RootDockNode = RootDockNode->PruneEmpty();
        }

        // Replace a node in the tree
        bool ReplaceNodeInTree(FFluxPrimeDockNodePtr& Current, const FFluxPrimeDockNodePtr& Target, const FFluxPrimeDockNodePtr& Replacement)
        {
            if (!Current.IsValid()) return false;
            if (Current == Target)
            {
                Current = Replacement;
                return true;
            }
            if (Current->NodeType == EDockNodeType::Split)
            {
                if (ReplaceNodeInTree(Current->FirstChild, Target, Replacement)) return true;
                if (ReplaceNodeInTree(Current->SecondChild, Target, Replacement)) return true;
            }
            return false;
        }

        // Rebuild the dock space widget
        void RebuildDockSpace()
        {
            if (DockSpace.IsValid())
            {
                DockSpace->SetRootNode(RootDockNode);
            }
        }

        // Load layout from settings or create default
        FFluxPrimeDockNodePtr LoadOrCreateDefaultLayout()
        {
            UFluxPrimeWorkbenchUserSettings* Settings = GetMutableDefault<UFluxPrimeWorkbenchUserSettings>();
            FString LayoutJsonStr = Settings->DockLayoutJson;

            if (LayoutJsonStr.IsEmpty())
            {
                GConfig->GetString(TEXT("FluxPrimeWorkbench"), TEXT("DockLayoutJson"), LayoutJsonStr, GEditorPerProjectIni);
                if (!LayoutJsonStr.IsEmpty())
                {
                    // Migrate from old ini if needed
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
                    return FFluxPrimeDockNode::FromJson(JsonObj);
                }
            }

            return CreateDefaultLayout();
        }

        // Create default layout
        FFluxPrimeDockNodePtr CreateDefaultLayout()
        {
            // Left column (0.22): Configs (top) / Archetypes (bottom)
            FFluxPrimeDockNodePtr LeftColumn = FFluxPrimeDockNode::CreateSplit(Orient_Vertical, 0.5f,
                FFluxPrimeDockNode::CreateLeafWell({ Panels::Configs }, Panels::Configs),
                FFluxPrimeDockNode::CreateLeafWell({ Panels::Archetypes }, Panels::Archetypes)
            );

            // Center column (0.53): StateGraph (top, 0.55) / IdentityVAT (bottom, 0.45)
            FFluxPrimeDockNodePtr CenterColumn = FFluxPrimeDockNode::CreateSplit(Orient_Vertical, 0.55f,
                FFluxPrimeDockNode::CreateLeafWell({ Panels::Graph }, Panels::Graph),
                FFluxPrimeDockNode::CreateLeafWell({ Panels::Inspector }, Panels::Inspector)
            );

            // Right column (0.25): ValidatorOrder
            FFluxPrimeDockNodePtr RightColumn = FFluxPrimeDockNode::CreateLeafWell({ Panels::Diagnostics }, Panels::Diagnostics);

            // Horizontal root: Left (0.22) / Center (0.53) / Right (0.25)
            // We build this as nested horizontal splits
            FFluxPrimeDockNodePtr LeftCenter = FFluxPrimeDockNode::CreateSplit(Orient_Horizontal, 0.22f / (0.22f + 0.53f), LeftColumn, CenterColumn);
            FFluxPrimeDockNodePtr Root = FFluxPrimeDockNode::CreateSplit(Orient_Horizontal, (0.22f + 0.53f) / (0.22f + 0.53f + 0.25f), LeftCenter, RightColumn);

            return Root;
        }

        // Save layout to settings
        void SaveLayout()
        {
            if (!RootDockNode.IsValid()) return;

            TSharedRef<FJsonObject> JsonObj = RootDockNode->ToJson();
            FString OutputString;
            TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputString);
            FJsonSerializer::Serialize(JsonObj, Writer);

            UFluxPrimeWorkbenchUserSettings* Settings = GetMutableDefault<UFluxPrimeWorkbenchUserSettings>();
            Settings->DockLayoutJson = OutputString;
            Settings->SaveConfig();
        }

        // ========================================================================
        // Existing panel creation and session logic (unchanged)
        // ========================================================================

    public:
        // Panel creation methods (public for Panels::MakePanel access)
        TSharedRef<SWidget> MakeConfigsPanel()
        {
            Configs.Reset();
            const TSharedRef<SWidget> Panel = MakeDropZone(true, SAssignNew(Configs, SScrollBox));
            FillConfigs();
            return Panel;
        }

        TSharedRef<SWidget> MakeArchetypesPanel()
        {
            Catalog.Reset();
            const TSharedRef<SWidget> Panel = MakeDropZone(false, SAssignNew(Catalog, SScrollBox));
            FillCatalog();
            return Panel;
        }

        TSharedRef<SWidget> MakeInspectorPanel()
        {
            return SNew(SSplitter)
                + SSplitter::Slot().Value(0.7f)[Details.ToSharedRef()]
                + SSplitter::Slot().Value(0.3f)[VATDetails.ToSharedRef()];
        }

        TSharedRef<SWidget> MakeGraphPanel()
        {
            GraphPanel = SNew(SFluxPrimeStateGraphPanel);
            if (Session->ActiveSelectedIdentity.IsValid())
            {
                GraphPanel->SetIdentity(Session->ActiveSelectedIdentity->StateIdentity.Get(), FName(TEXT("Crowds")));
            }
            return GraphPanel.ToSharedRef();
        }

        TSharedRef<SWidget> MakeDiagnosticsPanel()
        {
            Diagnostics.Reset();
            SAssignNew(Diagnostics, SScrollBox);
            FillDiagnostics();
            return Diagnostics.ToSharedRef();
        }

        void FillConfigs()
        {
            if (!Configs.IsValid()) return;
            Configs->ClearChildren();
            Configs->AddSlot()[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(TEXT("Workspace configs: drop Manager, DataStore, Systems, Debug or Catalog assets here.")))];
            AddConfigSlot(Configs, TEXT("Manager"), Session->ManagerConfig.Get(), [this] { Session->ManagerConfig.Reset(); });
            AddConfigSlot(Configs, TEXT("DataStore"), Session->ResolveEffectiveDataStore(), [this] { Session->DataStoreOverride.Reset(); });
            AddConfigSlot(Configs, TEXT("Systems"), Session->ResolveEffectiveSystemsConfig(), [this] { Session->SystemsConfigOverride.Reset(); });
            AddConfigSlot(Configs, TEXT("Debug"), Session->DebugConfig.Get(), [this] { Session->DebugConfig.Reset(); });
            AddConfigSlot(Configs, TEXT("Catalog"), Session->TargetCatalog.Get(), [this] { Session->TargetCatalog.Reset(); });
        }

        void FillCatalog()
        {
            if (!Catalog.IsValid()) return;
            Catalog->ClearChildren();
            Catalog->AddSlot()[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(TEXT("Archetypes and drafts: drop Identity, Catalog, State or Animation Data assets here.")))];
            Catalog->AddSlot()[SNew(SButton).Text(FText::FromString(TEXT("Create Draft")))
                .IsEnabled_Lambda([] { return !IsPIE(); }).OnClicked_Lambda([this]
                {
                    if (IsPIE()) return FReply::Handled();
                    TWeakPtr<FFluxPrimeWorkbenchSession> WeakSession = Session;
                    FluxPrimeAuthoringMenus::OpenDraftDialog([WeakSession](UFluxPrimeBaseIdentity* Identity)
                    {
                        if (const auto ActiveSession = WeakSession.Pin()) ActiveSession->AddAsset(Identity);
                    });
                    return FReply::Handled();
                })];
            Catalog->AddSlot()[SNew(SButton).Text(FText::FromString(TEXT("Register selected draft")))
                .IsEnabled_Lambda([this]
                {
                    return !IsPIE() && Session->TargetCatalog.IsValid() && Session->ActiveSelectedIdentity.IsValid() &&
                        !Session->TargetCatalog->ArchetypeEntityCatalog.ContainsByPredicate([this](const FFluxPrimeArchetypeEntityCatalog& Entry)
                        { return Entry.EntityIdentity == Session->ActiveSelectedIdentity.Get(); });
                })
                .OnClicked_Lambda([this]
                {
                    if (IsPIE()) return FReply::Handled();
                    TWeakPtr<SWorkbench> WeakWorkbench = SharedThis(this);
                    FluxPrimeAuthoringMenus::OpenRegistrationDialog(Session->ActiveSelectedIdentity.Get(),
                        [WeakWorkbench]
                        {
                            const auto Workbench = WeakWorkbench.Pin();
                            return Workbench ? Workbench->ResolveContext() : FFluxPrimeResolvedProfile();
                        }, [WeakWorkbench]
                        {
                            if (const auto Workbench = WeakWorkbench.Pin()) Workbench->RefreshSessionDetails();
                        });
                    return FReply::Handled();
                })];
            for (const auto Identity : Session->WorkspaceIdentities)
            {
                if (!Identity.IsValid()) continue;
                const bool bRegistered = Session->TargetCatalog.IsValid() && Session->TargetCatalog->ArchetypeEntityCatalog.ContainsByPredicate(
                    [Identity](const FFluxPrimeArchetypeEntityCatalog& Entry) { return Entry.EntityIdentity == Identity.Get(); });
                Catalog->AddSlot()[SNew(SButton).Text(FText::FromString(FString::Printf(TEXT("%s [%s]"),
                    *Identity->GetName(), bRegistered ? TEXT("Catalog") : TEXT("Draft"))))
                    .OnClicked_Lambda([this, Identity] { SelectIdentity(Identity.Get()); return FReply::Handled(); })];
            }
        }

        void FillDiagnostics()
        {
            if (!Diagnostics.IsValid()) return;
            Diagnostics->ClearChildren();

            const auto Context = ResolveContext();
            const auto Report = Session->Validate();
            Status->SetText(FText::FromString(Report.HasErrors()
                ? TEXT("Configuration validation failed.")
                : TEXT("Configuration validation passed. PIE behavior has not been tested.")));

            for (const auto& Diagnostic : Report.Diagnostics)
            {
                Diagnostics->AddSlot()[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
                    FString::Printf(TEXT("[%s/%s] %s %s"), *FluxPrimeEditor::SeverityToString(Diagnostic.Severity),
                        *FluxPrimeEditor::RoleToString(Diagnostic.Role), *Diagnostic.Code.ToString(),
                        *Diagnostic.Message)))];
            }
            if (!Context.EntityCatalog) return;

            for (int32 Index = 0; Index < Context.EntityCatalog->ArchetypeEntityCatalog.Num(); ++Index)
            {
                TWeakObjectPtr<UFluxPrimeBaseIdentity> Identity = Context.EntityCatalog->ArchetypeEntityCatalog[Index].EntityIdentity;
                const int32 Pool = Context.EntityCatalog->ArchetypeEntityCatalog[Index].TotalEntityOnPool;
                Diagnostics->AddSlot()[SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1)[SNew(SButton).Text(FText::FromString(
                        FString::Printf(TEXT("%d: %s (pool %d)"), Index, *GetNameSafe(Identity.Get()), Pool)))
                        .OnClicked_Lambda([this, Identity] { SelectIdentity(Identity.Get()); return FReply::Handled(); })]
                    + SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("Up"))).IsEnabled_Lambda([] { return !IsPIE(); })
                        .OnClicked_Lambda([this, Index] { MoveCatalog(Index, Index - 1); return FReply::Handled(); })]
                    + SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("Down"))).IsEnabled_Lambda([] { return !IsPIE(); })
                        .OnClicked_Lambda([this, Index] { MoveCatalog(Index, Index + 1); return FReply::Handled(); })]];
            }
        }

        void Refresh()
        {
            FillConfigs();
            FillCatalog();
            FillDiagnostics();
        }

        void InspectAsset(UObject* Asset)
        {
            Session->ActiveInspectedObject = Asset;
            Session->ActiveSelectedIdentity.Reset();
            Details->SetObject(Asset);
            VATDetails->SetObject(nullptr);
            if (GraphPanel.IsValid()) GraphPanel->SetIdentity(nullptr, FName(TEXT("Crowds")));
        }

        void SelectIdentity(UFluxPrimeBaseIdentity* Identity)
        {
            Session->ActiveSelectedIdentity = Identity;
            Session->ActiveInspectedObject = Identity;
            Details->SetObject(Identity);

            UFluxPrimeAnimationData* Animation = nullptr;
            if (const auto* Crowds = Cast<UFluxPrimeCrowdsIdentity>(Identity)) Animation = Crowds->AnimationData.LoadSynchronous();
            VATDetails->SetObject(Animation);

            if (GraphPanel.IsValid())
            {
                GraphPanel->SetIdentity(Identity ? Identity->StateIdentity.Get() : nullptr, FName(TEXT("Crowds")));
            }
        }

        void PreviewSystems()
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
                SystemPreview.Client.HasErrors() ? TEXT("fails") : TEXT("passes"), *Order)));
        }

        void ApplySystems()
        {
            if (FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(TEXT("Apply the previewed system order?"))) != EAppReturnType::Yes) return;
            FString Error;
            const bool bApplied = FFluxPrimeOrderingService::ApplySystemOrder(ResolveContext(), SystemPreview, Error);
            SystemPreview = FFluxPrimeOrderPreview();
            Status->SetText(FText::FromString(bApplied ? TEXT("System order applied. Undo restores the previous order.") : Error));
            Refresh();
        }

        void MoveCatalog(int32 FromIndex, int32 ToIndex)
        {
            const auto Context = ResolveContext();
            const auto Preview = FFluxPrimeOrderingService::PreviewCatalogReorder(Context, FromIndex, ToIndex);
            if (!Preview.bSucceeded)
            {
                Status->SetText(FText::FromString(FString::Printf(TEXT("Catalog reorder rejected: %s"), *Preview.Error)));
                return;
            }
            FString Ordinals = TEXT("New ordinals:\n");
            for (const FString& Label : Preview.Labels) Ordinals += Label + TEXT("\n");
            if (FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(
                FString::Printf(TEXT("%s\nCrowdType and global state ids depend on catalog order. Apply?"), *Ordinals))) != EAppReturnType::Yes) return;
            FString Error;
            const bool bApplied = FFluxPrimeOrderingService::ApplyCatalogReorder(Context, Preview, Error);
            Status->SetText(FText::FromString(bApplied ? TEXT("Catalog reordered. Undo restores the previous ordinals.") : Error));
            Refresh();
        }

        TSharedRef<SWidget> MakeDropZone(bool bConfigs, TSharedRef<SWidget> Content)
        {
            return SNew(SDropTarget)
                .OnAllowDrop_Lambda([bConfigs](TSharedPtr<FDragDropOperation> Operation)
                {
                    if (IsPIE() || !Operation || !Operation->IsOfType<FAssetDragDropOp>()) return false;
                    const auto Assets = StaticCastSharedPtr<FAssetDragDropOp>(Operation);
                    return !Assets->GetAssets().IsEmpty() && Assets->GetAssets().ContainsByPredicate(
                        [bConfigs](const FAssetData& Asset) { return AcceptsClass(Asset.GetClass(), bConfigs); });
                })
                .OnDropped_Lambda([this, bConfigs](const FGeometry&, const FDragDropEvent& Event)
                {
                    const auto Operation = Event.GetOperationAs<FAssetDragDropOp>();
                    if (IsPIE() || !Operation) return FReply::Unhandled();
                    bool bAccepted = false;
                    for (const FAssetData& Asset : Operation->GetAssets())
                    {
                        if (AcceptsClass(Asset.GetClass(), bConfigs)) bAccepted |= Session->AddAsset(Asset.GetAsset());
                    }
                    if (!bAccepted) return FReply::Unhandled();
                    Refresh();
                    if (auto* Identity = Cast<UFluxPrimeBaseIdentity>(Session->ActiveInspectedObject.Get())) SelectIdentity(Identity);
                    else InspectAsset(Session->ActiveInspectedObject.Get());
                    return FReply::Handled();
                })[Content];
        }

        FFluxPrimeResolvedProfile ResolveContext() const
        {
            return Session->ResolveContext();
        }

        void AddConfigSlot(TSharedPtr<SScrollBox> Into, const TCHAR* Label, UObject* Asset, TFunction<void()> Clear)
        {
            TWeakObjectPtr<UObject> WeakAsset = Asset;
            Into->AddSlot()[SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1)[SNew(SButton)
                    .Text(FText::FromString(FString::Printf(TEXT("%s: %s"), Label, Asset ? *Asset->GetName() : TEXT("None"))))
                    .IsEnabled(Asset != nullptr).OnClicked_Lambda([this, WeakAsset]
                    {
                        InspectAsset(WeakAsset.Get()); return FReply::Handled();
                    })]
                + SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("Clear")))
                    .ToolTipText(FText::FromString(TEXT("Clear this explicit slot. DataStore and Systems fall back to the loaded Manager.")))
                    .OnClicked_Lambda([this, Clear] { Clear(); Session->OnSessionChanged.Broadcast(); Refresh(); return FReply::Handled(); })]];
        }

        static bool AcceptsClass(const UClass* Class, bool bConfigs)
        {
            if (!Class) return false;
            if (Class->IsChildOf(UFluxPrimeEntityCatalogIdentity::StaticClass())) return true;
            if (bConfigs) return Class->IsChildOf(UManagerConfiguration::StaticClass()) ||
                Class->IsChildOf(UFluxPrimeDataStoreIdentity::StaticClass()) ||
                Class->IsChildOf(USystemsConfiguration::StaticClass()) ||
                Class->IsChildOf(UFluxPrimeDebugConfiguration::StaticClass());
            return Class->IsChildOf(UFluxPrimeBaseIdentity::StaticClass()) ||
                Class->IsChildOf(UFluxPrimeStateIdentity::StaticClass()) ||
                Class->IsChildOf(UFluxPrimeAnimationData::StaticClass());
        }

        bool IsSessionRelevant(const UObject* Object) const
        {
            if (!Object || !Session.IsValid()) return false;
            const UPackage* Package = Object->GetOutermost();
            auto Same = [Object, Package](const UObject* Asset)
            {
                return Asset && (Asset == Object || Asset->GetOutermost() == Package);
            };
            if (Same(Session->ManagerConfig.Get()) || Same(Session->DataStoreOverride.Get()) ||
                Same(Session->SystemsConfigOverride.Get()) || Same(Session->DebugConfig.Get()) ||
                Same(Session->TargetCatalog.Get()))
            {
                return true;
            }
            for (const auto& Identity : Session->WorkspaceIdentities)
            {
                if (Same(Identity.Get())) return true;
            }
            return false;
        }

        void RefreshSessionDetails()
        {
            SystemPreview = FFluxPrimeOrderPreview();
            Details->ForceRefresh();
            VATDetails->ForceRefresh();
            bStale = true;
        }

        TSharedRef<SWidget> MakePanelsMenu()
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

                const FText Label = FText::FromString(FString::Printf(TEXT("%s %s"), bIsOpen ? TEXT("[x]") : TEXT("[ ]"),
                    *Panels::Title(Id).ToString()));

                Menu.AddMenuEntry(Label, FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([this, Id, bIsOpen]
                {
                    if (bIsOpen)
                    {
                        // Activate existing panel - find its well and activate
                        if (RootDockNode.IsValid())
                        {
                            if (auto Well = RootDockNode->FindLeafWellContaining(Id))
                            {
                                Well->ActivePanelId = Id;
                                RebuildDockSpace();
                            }
                        }
                        return;
                    }
                    AddPanel(Id);
                })));
            }

            Menu.AddMenuSeparator();
            Menu.AddMenuEntry(FText::FromString(TEXT("Reset Default Layout")), FText::GetEmpty(), FSlateIcon(),
                FUIAction(FExecuteAction::CreateLambda([this]
                {
                    ResetLayout();
                })));
            return Menu.MakeWidget();
        }

        // Member variables
        TSharedPtr<FFluxPrimeWorkbenchSession> Session;
        TWeakPtr<SDockTab> OwnerTab;
        FDelegateHandle ChangedHandle;
        bool bStale = false;
        double LastRefresh = 0;
        FFluxPrimeOrderPreview SystemPreview;

        // Dock layout
        FFluxPrimeDockNodePtr RootDockNode;
        TSharedPtr<SFluxPrimeDockSpace> DockSpace;

        // Panel widgets
        TSharedPtr<SScrollBox> Configs, Catalog, Diagnostics;
        TSharedPtr<STextBlock> Status;
        TSharedPtr<IDetailsView> Details, VATDetails;
        TSharedPtr<SFluxPrimeStateGraphPanel> GraphPanel;
    };

    // ========================================================================
    // SFluxPrimeDockSpace method implementations (after SWorkbench is fully defined)
    // ========================================================================

    FReply SFluxPrimeDockSpace::OnCloseTab(FName PanelId)
    {
        if (WeakWorkbench.IsValid())
        {
            WeakWorkbench.Pin()->ClosePanel(PanelId);
        }
        return FReply::Handled();
    }

    TSharedRef<SWidget> SFluxPrimeDockSpace::OnCreatePanel(FName PanelId)
    {
        if (WeakWorkbench.IsValid())
        {
            return Panels::MakePanel(PanelId, WeakWorkbench);
        }
        return SNew(STextBlock).Text(FText::FromString(TEXT("Unknown Panel")));
    }

    // ========================================================================
    // Panel Factory Implementation (now that SWorkbench is fully defined)
    // ========================================================================

    TSharedRef<SWidget> Panels::MakePanel(const FName Id, TWeakPtr<SWorkbench> WeakWorkbench)
    {
        if (const TSharedPtr<SWorkbench> Workbench = WeakWorkbench.Pin())
        {
            if (Id == Configs) return Workbench->MakeConfigsPanel();
            if (Id == Archetypes) return Workbench->MakeArchetypesPanel();
            if (Id == Inspector) return Workbench->MakeInspectorPanel();
            if (Id == Graph) return Workbench->MakeGraphPanel();
            if (Id == Diagnostics) return Workbench->MakeDiagnosticsPanel();
        }
        return SNew(STextBlock).Text(FText::FromString(TEXT("Unknown Panel")));
    }

    // ========================================================================
    // Module Registration
    // ========================================================================

    void Register()
    {
        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabName, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs& Args)
        {
            const TSharedRef<SDockTab> Tab = SNew(SDockTab).TabRole(ETabRole::NomadTab);
            Tab->SetContent(SNew(SWorkbench).OwnerTab(Tab));
            return Tab;
        })).SetDisplayName(FText::FromString(TEXT("FluxPrime Entity & Behavior Workbench")))
            .SetAutoGenerateMenuEntry(false);
    }

    void Unregister()
    {
        // Close live tabs first so no widget outlives this module's code and callbacks.
        if (const TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(TabName)))
        {
            Tab->RequestCloseTab();
        }
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabName);
    }
}