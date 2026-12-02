#pragma once

#include "CoreMinimal.h"
#include "Widgets/Layout/SSplitter.h"

class FJsonObject;

namespace FluxPrimeWorkbench
{
	enum class EDockNodeType : uint8
	{
		Split,
		LeafWell
	};

	enum class EDockDropZone : uint8
	{
		None,
		Left,
		Right,
		Top,
		Bottom,
		Center
	};

	/**
	 * Serializable binary tree node representing embedded Workbench docks (Split or LeafWell).
	 */
	struct FFluxPrimeDockNode : public TSharedFromThis<FFluxPrimeDockNode>
	{
		EDockNodeType NodeType = EDockNodeType::LeafWell;

		// Split node fields
		EOrientation SplitOrientation = Orient_Horizontal;
		float SplitRatio = 0.5f; // clamped 0.1..0.9
		TSharedPtr<FFluxPrimeDockNode> FirstChild;
		TSharedPtr<FFluxPrimeDockNode> SecondChild;

		// Leaf well fields
		TArray<FName> PanelIds;
		FName ActivePanelId = NAME_None;

		FFluxPrimeDockNode() = default;

		static TSharedPtr<FFluxPrimeDockNode> CreateSplit(
			EOrientation InOrientation,
			float InRatio,
			TSharedPtr<FFluxPrimeDockNode> InFirst,
			TSharedPtr<FFluxPrimeDockNode> InSecond);

		static TSharedPtr<FFluxPrimeDockNode> CreateLeafWell(
			const TArray<FName>& InPanelIds,
			FName InActiveId = NAME_None);

		TSharedRef<FJsonObject> ToJson() const;
		static TSharedPtr<FFluxPrimeDockNode> FromJson(const TSharedPtr<FJsonObject>& Obj);

		void CollectAllPanelIds(TArray<FName>& OutIds) const;
		TSharedPtr<FFluxPrimeDockNode> FindLeafWellContaining(FName PanelId);
		static TSharedPtr<FFluxPrimeDockNode> FindFirstLeafWell(const TSharedPtr<FFluxPrimeDockNode>& Node);

		bool RemovePanelId(FName PanelId);
		bool HasAnyPanels() const;
		TSharedPtr<FFluxPrimeDockNode> PruneEmpty();

		static bool ReplaceNodeInTree(
			TSharedPtr<FFluxPrimeDockNode>& Current,
			const TSharedPtr<FFluxPrimeDockNode>& Target,
			const TSharedPtr<FFluxPrimeDockNode>& Replacement);

		static void SplitWell(
			TSharedPtr<FFluxPrimeDockNode>& RootNode,
			TSharedPtr<FFluxPrimeDockNode>& TargetNode,
			FName NewPanelId,
			EDockDropZone Zone);
	};

	using FFluxPrimeDockNodePtr = TSharedPtr<FFluxPrimeDockNode>;
}