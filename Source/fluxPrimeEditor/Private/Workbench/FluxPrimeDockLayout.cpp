#include "Workbench/FluxPrimeDockLayout.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

namespace FluxPrimeWorkbench
{
	TSharedPtr<FFluxPrimeDockNode> FFluxPrimeDockNode::CreateSplit(
		EOrientation InOrientation,
		float InRatio,
		TSharedPtr<FFluxPrimeDockNode> InFirst,
		TSharedPtr<FFluxPrimeDockNode> InSecond)
	{
		TSharedPtr<FFluxPrimeDockNode> Node = MakeShared<FFluxPrimeDockNode>();
		Node->NodeType = EDockNodeType::Split;
		Node->SplitOrientation = InOrientation;
		Node->SplitRatio = FMath::Clamp(InRatio, 0.1f, 0.9f);
		Node->FirstChild = MoveTemp(InFirst);
		Node->SecondChild = MoveTemp(InSecond);
		return Node;
	}

	TSharedPtr<FFluxPrimeDockNode> FFluxPrimeDockNode::CreateLeafWell(
		const TArray<FName>& InPanelIds,
		FName InActiveId)
	{
		TSharedPtr<FFluxPrimeDockNode> Node = MakeShared<FFluxPrimeDockNode>();
		Node->NodeType = EDockNodeType::LeafWell;
		Node->PanelIds = InPanelIds;
		Node->ActivePanelId = (InActiveId.IsNone() && InPanelIds.Num() > 0) ? InPanelIds[0] : InActiveId;
		return Node;
	}

	TSharedRef<FJsonObject> FFluxPrimeDockNode::ToJson() const
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("Type"), NodeType == EDockNodeType::Split ? TEXT("Split") : TEXT("LeafWell"));

		if (NodeType == EDockNodeType::Split)
		{
			Obj->SetStringField(TEXT("Orientation"), SplitOrientation == Orient_Horizontal ? TEXT("Horizontal") : TEXT("Vertical"));
			Obj->SetNumberField(TEXT("SplitRatio"), SplitRatio);
			if (FirstChild.IsValid())
			{
				Obj->SetObjectField(TEXT("FirstChild"), FirstChild->ToJson());
			}
			if (SecondChild.IsValid())
			{
				Obj->SetObjectField(TEXT("SecondChild"), SecondChild->ToJson());
			}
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

	TSharedPtr<FFluxPrimeDockNode> FFluxPrimeDockNode::FromJson(const TSharedPtr<FJsonObject>& Obj)
	{
		if (!Obj.IsValid())
		{
			return CreateLeafWell({});
		}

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
			double RatioVal = 0.5;
			if (Obj->TryGetNumberField(TEXT("SplitRatio"), RatioVal))
			{
				Node->SplitRatio = FMath::Clamp(static_cast<float>(RatioVal), 0.1f, 0.9f);
			}

			const TSharedPtr<FJsonObject>* FirstObj = nullptr;
			if (Obj->TryGetObjectField(TEXT("FirstChild"), FirstObj) && FirstObj && FirstObj->IsValid())
			{
				Node->FirstChild = FromJson(*FirstObj);
			}
			const TSharedPtr<FJsonObject>* SecondObj = nullptr;
			if (Obj->TryGetObjectField(TEXT("SecondChild"), SecondObj) && SecondObj && SecondObj->IsValid())
			{
				Node->SecondChild = FromJson(*SecondObj);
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

	void FFluxPrimeDockNode::CollectAllPanelIds(TArray<FName>& OutIds) const
	{
		if (NodeType == EDockNodeType::LeafWell)
		{
			OutIds.Append(PanelIds);
		}
		else
		{
			if (FirstChild.IsValid())
			{
				FirstChild->CollectAllPanelIds(OutIds);
			}
			if (SecondChild.IsValid())
			{
				SecondChild->CollectAllPanelIds(OutIds);
			}
		}
	}

	TSharedPtr<FFluxPrimeDockNode> FFluxPrimeDockNode::FindLeafWellContaining(FName PanelId)
	{
		if (NodeType == EDockNodeType::LeafWell)
		{
			if (PanelIds.Contains(PanelId))
			{
				return AsShared();
			}
			return nullptr;
		}
		if (FirstChild.IsValid())
		{
			if (TSharedPtr<FFluxPrimeDockNode> Found = FirstChild->FindLeafWellContaining(PanelId))
			{
				return Found;
			}
		}
		if (SecondChild.IsValid())
		{
			if (TSharedPtr<FFluxPrimeDockNode> Found = SecondChild->FindLeafWellContaining(PanelId))
			{
				return Found;
			}
		}
		return nullptr;
	}

	TSharedPtr<FFluxPrimeDockNode> FFluxPrimeDockNode::FindFirstLeafWell(const TSharedPtr<FFluxPrimeDockNode>& Node)
	{
		if (!Node.IsValid())
		{
			return nullptr;
		}
		if (Node->NodeType == EDockNodeType::LeafWell)
		{
			return Node;
		}
		if (TSharedPtr<FFluxPrimeDockNode> First = FindFirstLeafWell(Node->FirstChild))
		{
			return First;
		}
		return FindFirstLeafWell(Node->SecondChild);
	}

	bool FFluxPrimeDockNode::RemovePanelId(FName PanelId)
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
		if (FirstChild.IsValid())
		{
			bRemoved |= FirstChild->RemovePanelId(PanelId);
		}
		if (SecondChild.IsValid())
		{
			bRemoved |= SecondChild->RemovePanelId(PanelId);
		}
		return bRemoved;
	}

	bool FFluxPrimeDockNode::HasAnyPanels() const
	{
		if (NodeType == EDockNodeType::LeafWell)
		{
			return PanelIds.Num() > 0;
		}
		return (FirstChild.IsValid() && FirstChild->HasAnyPanels()) ||
			(SecondChild.IsValid() && SecondChild->HasAnyPanels());
	}

	TSharedPtr<FFluxPrimeDockNode> FFluxPrimeDockNode::PruneEmpty()
	{
		if (NodeType == EDockNodeType::LeafWell)
		{
			return PanelIds.Num() > 0 ? AsShared() : TSharedPtr<FFluxPrimeDockNode>();
		}

		TSharedPtr<FFluxPrimeDockNode> PrunedFirst = FirstChild.IsValid() ? FirstChild->PruneEmpty() : nullptr;
		TSharedPtr<FFluxPrimeDockNode> PrunedSecond = SecondChild.IsValid() ? SecondChild->PruneEmpty() : nullptr;

		if (!PrunedFirst && !PrunedSecond)
		{
			return nullptr;
		}
		if (!PrunedFirst)
		{
			return PrunedSecond;
		}
		if (!PrunedSecond)
		{
			return PrunedFirst;
		}

		FirstChild = PrunedFirst;
		SecondChild = PrunedSecond;
		return AsShared();
	}

	bool FFluxPrimeDockNode::ReplaceNodeInTree(
		TSharedPtr<FFluxPrimeDockNode>& Current,
		const TSharedPtr<FFluxPrimeDockNode>& Target,
		const TSharedPtr<FFluxPrimeDockNode>& Replacement)
	{
		if (!Current.IsValid())
		{
			return false;
		}
		if (Current == Target)
		{
			Current = Replacement;
			return true;
		}
		if (Current->NodeType == EDockNodeType::Split)
		{
			if (ReplaceNodeInTree(Current->FirstChild, Target, Replacement))
			{
				return true;
			}
			if (ReplaceNodeInTree(Current->SecondChild, Target, Replacement))
			{
				return true;
			}
		}
		return false;
	}

	void FFluxPrimeDockNode::SplitWell(
		TSharedPtr<FFluxPrimeDockNode>& RootNode,
		TSharedPtr<FFluxPrimeDockNode>& TargetNode,
		FName NewPanelId,
		EDockDropZone Zone)
	{
		if (!TargetNode.IsValid() || TargetNode->NodeType != EDockNodeType::LeafWell)
		{
			return;
		}

		FFluxPrimeDockNodePtr NewLeaf = CreateLeafWell({ NewPanelId }, NewPanelId);
		const EOrientation SplitOrientation = (Zone == EDockDropZone::Left || Zone == EDockDropZone::Right)
			? Orient_Horizontal
			: Orient_Vertical;
		constexpr float Ratio = 0.5f;

		FFluxPrimeDockNodePtr NewSplit = (Zone == EDockDropZone::Left || Zone == EDockDropZone::Top)
			? CreateSplit(SplitOrientation, Ratio, NewLeaf, TargetNode)
			: CreateSplit(SplitOrientation, Ratio, TargetNode, NewLeaf);

		ReplaceNodeInTree(RootNode, TargetNode, NewSplit);
		if (RootNode.IsValid())
		{
			RootNode = RootNode->PruneEmpty();
		}
	}
}