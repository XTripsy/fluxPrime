// Copyright Epic Games, Inc. All Rights Reserved.

#include "Workbench/FluxPrimeStateGraphGeometry.h"

namespace
{
FVector2D GraphToLocalPos(const FVector2D& GraphPosition, const FVector2D& Pan, const float Zoom)
{
	return GraphPosition * Zoom + Pan;
}

float Cross2D(const FVector2D& A, const FVector2D& B)
{
	return static_cast<float>(A.X * B.Y - A.Y * B.X);
}
}

EFluxPrimeGraphZoomLOD FFluxPrimeStateGraphGeometry::ResolveZoomLOD(const float Zoom)
{
	if (Zoom < CompactZoomThreshold)
	{
		return EFluxPrimeGraphZoomLOD::Overview;
	}
	if (Zoom < FullZoomThreshold)
	{
		return EFluxPrimeGraphZoomLOD::Compact;
	}
	return EFluxPrimeGraphZoomLOD::Full;
}

FString FFluxPrimeStateGraphGeometry::FormatShortStructName(const FString& RawStructName, const FName DomainName)
{
	if (RawStructName.IsEmpty())
	{
		return TEXT("no logic");
	}

	FString Short = RawStructName;
	static const FString CorePrefix(TEXT("FluxPrime"));
	if (Short.StartsWith(CorePrefix, ESearchCase::CaseSensitive) && Short.Len() > CorePrefix.Len())
	{
		Short = Short.Mid(CorePrefix.Len());
	}

	if (!DomainName.IsNone())
	{
		const FString DomainPrefix = DomainName.ToString();
		if (Short.StartsWith(DomainPrefix, ESearchCase::CaseSensitive) && Short.Len() > DomainPrefix.Len())
		{
			Short = Short.Mid(DomainPrefix.Len());
		}
	}

	return Short;
}

FString FFluxPrimeStateGraphGeometry::FormatArrowCount(const int32 TransitionCount)
{
	return TransitionCount == 1
		? TEXT("1 arrow")
		: FString::Printf(TEXT("%d arrows"), TransitionCount);
}

FString FFluxPrimeStateGraphGeometry::FormatNodeSubtitle(const FString& RawStructName, const int32 TransitionCount,
	const FName DomainName)
{
	return FString::Printf(TEXT("%s | %s"), *FormatShortStructName(RawStructName, DomainName), *FormatArrowCount(TransitionCount));
}

FString FFluxPrimeStateGraphGeometry::TruncateWithEllipsis(const FString& Text, const float MaxWidth,
	TFunctionRef<float(const FString&)> MeasureWidthFn)
{
	if (MaxWidth <= 0.0f || Text.IsEmpty())
	{
		return FString();
	}

	if (MeasureWidthFn(Text) <= MaxWidth)
	{
		return Text;
	}

	static const FString Ellipsis(TEXT("..."));
	if (MeasureWidthFn(Ellipsis) > MaxWidth)
	{
		return Ellipsis;
	}

	int32 Low = 0;
	int32 High = Text.Len();
	while (Low < High)
	{
		const int32 Mid = (Low + High + 1) / 2;
		const FString Candidate = Text.Left(Mid) + Ellipsis;
		if (MeasureWidthFn(Candidate) <= MaxWidth)
		{
			Low = Mid;
		}
		else
		{
			High = Mid - 1;
		}
	}

	return Low > 0 ? (Text.Left(Low) + Ellipsis) : Ellipsis;
}

float FFluxPrimeStateGraphGeometry::ComputeNodeWidth(const float TitleWidth, const float SubtitleWidth)
{
	const float ContentWidth = FMath::Max(TitleWidth, SubtitleWidth) + NodeHorizontalPadding;
	return FMath::Clamp(ContentWidth, MinNodeWidth, MaxNodeWidth);
}

FVector2D FFluxPrimeStateGraphGeometry::ComputeAutoArrangeSpacing(TConstArrayView<FVector2D> NodeSizes)
{
	float MaxW = MinNodeWidth;
	float MaxH = NodeHeight;
	for (const FVector2D& Size : NodeSizes)
	{
		MaxW = FMath::Max(MaxW, static_cast<float>(Size.X));
		MaxH = FMath::Max(MaxH, static_cast<float>(Size.Y));
	}
	return FVector2D(MaxW + MinColumnGap, MaxH + MinRowGap);
}

FBox2D FFluxPrimeStateGraphGeometry::ComputeNodeLocalBounds(const FVector2D& GraphPos, const FVector2D& GraphSize,
	const FVector2D& Pan, const float Zoom)
{
	const FVector2D Min = GraphToLocalPos(GraphPos, Pan, Zoom);
	return FBox2D(Min, Min + GraphSize * Zoom);
}

FVector2D FFluxPrimeStateGraphGeometry::ClipRayToBoxBorder(const FBox2D& Box, const FVector2D& OutwardDir)
{
	const FVector2D Center = Box.GetCenter();
	const FVector2D Extent = Box.GetExtent();
	const FVector2D Dir = OutwardDir.IsNearlyZero() ? FVector2D(1.0, 0.0) : OutwardDir;

	const double AbsX = FMath::Abs(Dir.X);
	const double AbsY = FMath::Abs(Dir.Y);
	const double Tx = AbsX > KINDA_SMALL_NUMBER ? (Extent.X / AbsX) : BIG_NUMBER;
	const double Ty = AbsY > KINDA_SMALL_NUMBER ? (Extent.Y / AbsY) : BIG_NUMBER;
	const double T = FMath::Min(Tx, Ty);
	return Center + Dir * T;
}

FVector2D FFluxPrimeStateGraphGeometry::EvaluateCubicBezier(const FVector2D& P0, const FVector2D& P1,
	const FVector2D& P2, const FVector2D& P3, const float T)
{
	const float U = 1.0f - T;
	const float U2 = U * U;
	const float T2 = T * T;
	return P0 * (U2 * U) + P1 * (3.0f * U2 * T) + P2 * (3.0f * U * T2) + P3 * (T2 * T);
}

FVector2D FFluxPrimeStateGraphGeometry::EvaluateCubicBezierTangent(const FVector2D& P0, const FVector2D& P1,
	const FVector2D& P2, const FVector2D& P3, const float T)
{
	const float U = 1.0f - T;
	return (P1 - P0) * (3.0f * U * U) + (P2 - P1) * (6.0f * U * T) + (P3 - P2) * (3.0f * T * T);
}

float FFluxPrimeStateGraphGeometry::PointToSegmentDistance2D(const FVector2D& Point, const FVector2D& A,
	const FVector2D& B)
{
	const FVector2D AB = B - A;
	const double LengthSq = AB.SizeSquared();
	if (LengthSq <= KINDA_SMALL_NUMBER)
	{
		return static_cast<float>(FVector2D::Distance(Point, A));
	}

	const double T = FMath::Clamp(FVector2D::DotProduct(Point - A, AB) / LengthSq, 0.0, 1.0);
	const FVector2D Closest = A + AB * T;
	return static_cast<float>(FVector2D::Distance(Point, Closest));
}

bool FFluxPrimeStateGraphGeometry::PointInTriangle2D(const FVector2D& Point, const FVector2D& A,
	const FVector2D& B, const FVector2D& C)
{
	const float D1 = Cross2D(B - A, Point - A);
	const float D2 = Cross2D(C - B, Point - B);
	const float D3 = Cross2D(A - C, Point - C);

	const bool bHasNeg = (D1 < -KINDA_SMALL_NUMBER) || (D2 < -KINDA_SMALL_NUMBER) || (D3 < -KINDA_SMALL_NUMBER);
	const bool bHasPos = (D1 > KINDA_SMALL_NUMBER) || (D2 > KINDA_SMALL_NUMBER) || (D3 > KINDA_SMALL_NUMBER);
	return !(bHasNeg && bHasPos);
}

TArray<FFluxPrimeGraphEdgeGeometry> FFluxPrimeStateGraphGeometry::BuildEdgeGeometries(
	TConstArrayView<FFluxPrimeGraphNodeRect> Nodes,
	TConstArrayView<FFluxPrimeGraphEdgeInput> Edges,
	const FVector2D& Pan,
	const float Zoom,
	TFunctionRef<FVector2D(const FString&)> MeasureBadgeTextFn)
{
	TArray<FFluxPrimeGraphEdgeGeometry> Result;
	Result.Reserve(Edges.Num());

	const EFluxPrimeGraphZoomLOD ZoomLOD = ResolveZoomLOD(Zoom);
	const bool bShowBadges = (ZoomLOD == EFluxPrimeGraphZoomLOD::Full);

	// Group non-self edges by unordered node pair so bidirectional & parallel edges separate cleanly.
	TMap<TPair<int32, int32>, TArray<int32>> CorridorGroups;
	TMap<int32, TArray<int32>> SelfLoopGroups;

	for (int32 EdgeIndex = 0; EdgeIndex < Edges.Num(); ++EdgeIndex)
	{
		const FFluxPrimeGraphEdgeInput& Edge = Edges[EdgeIndex];
		if (!Nodes.IsValidIndex(Edge.SourceNodeIndex) || !Nodes.IsValidIndex(Edge.TargetNodeIndex))
		{
			continue;
		}

		if (Edge.SourceNodeIndex == Edge.TargetNodeIndex)
		{
			SelfLoopGroups.FindOrAdd(Edge.SourceNodeIndex).Add(EdgeIndex);
		}
		else
		{
			const TPair<int32, int32> Key(
				FMath::Min(Edge.SourceNodeIndex, Edge.TargetNodeIndex),
				FMath::Max(Edge.SourceNodeIndex, Edge.TargetNodeIndex));
			CorridorGroups.FindOrAdd(Key).Add(EdgeIndex);
		}
	}

	const float ArrowLength = FMath::Clamp(12.0f * Zoom, MinArrowLengthPx, MaxArrowLengthPx);
	const float ArrowHalfWidth = ArrowLength * 0.55f;
	const float BadgeOffsetPx = FMath::Clamp(13.0f * Zoom, 9.0f, 20.0f);
	const float BadgePadX = FMath::Clamp(5.0f * Zoom, 4.0f, 8.0f);
	const float BadgePadY = FMath::Clamp(2.0f * Zoom, 2.0f, 4.0f);

	for (int32 EdgeIndex = 0; EdgeIndex < Edges.Num(); ++EdgeIndex)
	{
		const FFluxPrimeGraphEdgeInput& Edge = Edges[EdgeIndex];
		if (!Nodes.IsValidIndex(Edge.SourceNodeIndex) || !Nodes.IsValidIndex(Edge.TargetNodeIndex))
		{
			continue;
		}

		const FFluxPrimeGraphNodeRect& Source = Nodes[Edge.SourceNodeIndex];
		const FFluxPrimeGraphNodeRect& Target = Nodes[Edge.TargetNodeIndex];
		const FBox2D SourceBox(Source.Position, Source.Position + Source.Size);
		const FBox2D TargetBox(Target.Position, Target.Position + Target.Size);

		FFluxPrimeGraphEdgeGeometry Geo;
		Geo.Id = Edge.Id;
		Geo.BadgeText = Edge.BadgeText;
		Geo.bIsSelfLoop = (Edge.SourceNodeIndex == Edge.TargetNodeIndex);

		FVector2D P0Graph;
		FVector2D P1Graph;
		FVector2D P2Graph;
		FVector2D P3Graph;
		FVector2D OutwardBadgeNormal(0.0, -1.0);

		if (Geo.bIsSelfLoop)
		{
			const TArray<int32>& Group = SelfLoopGroups.FindChecked(Edge.SourceNodeIndex);
			const int32 LoopOrdinal = FMath::Max(0, Group.IndexOfByKey(EdgeIndex));

			const double StartFrac = FMath::Clamp(0.68 + 0.05 * LoopOrdinal, 0.56, 0.90);
			const double EndFrac = FMath::Clamp(0.32 - 0.05 * LoopOrdinal, 0.10, 0.44);
			const double ArchHeight = SelfLoopBaseHeight + LoopOrdinal * SelfLoopLayerStep;
			const double ArchSpread = 22.0 + LoopOrdinal * 12.0;

			P0Graph = Source.Position + FVector2D(Source.Size.X * StartFrac, 0.0);
			P3Graph = Source.Position + FVector2D(Source.Size.X * EndFrac, 0.0);
			P1Graph = P0Graph + FVector2D(ArchSpread, -ArchHeight);
			P2Graph = P3Graph + FVector2D(-ArchSpread, -ArchHeight);
		}
		else
		{
			const int32 MinIdx = FMath::Min(Edge.SourceNodeIndex, Edge.TargetNodeIndex);
			const int32 MaxIdx = FMath::Max(Edge.SourceNodeIndex, Edge.TargetNodeIndex);
			const TPair<int32, int32> Key(MinIdx, MaxIdx);
			const TArray<int32>& Group = CorridorGroups.FindChecked(Key);
			const int32 Count = Group.Num();
			const int32 LaneIndex = FMath::Max(0, Group.IndexOfByKey(EdgeIndex));

			const FVector2D MinCenter = Nodes[MinIdx].Position + Nodes[MinIdx].Size * 0.5;
			const FVector2D MaxCenter = Nodes[MaxIdx].Position + Nodes[MaxIdx].Size * 0.5;
			FVector2D CanonicalDir = (MaxCenter - MinCenter).GetSafeNormal();
			if (CanonicalDir.IsNearlyZero())
			{
				CanonicalDir = FVector2D(1.0, 0.0);
			}
			const FVector2D CanonicalNormal(-CanonicalDir.Y, CanonicalDir.X);

			const FVector2D SourceCenter = SourceBox.GetCenter();
			const FVector2D TargetCenter = TargetBox.GetCenter();

			const float OffsetIndex = (Count > 1)
				? (static_cast<float>(LaneIndex) - static_cast<float>(Count - 1) * 0.5f)
				: 0.0f;
			const float LaneOffset = OffsetIndex * ParallelLaneSpacing;
			if (Count > 1 && !FMath::IsNearlyZero(OffsetIndex))
			{
				OutwardBadgeNormal = (OffsetIndex < 0.0f) ? -CanonicalNormal : CanonicalNormal;
			}
			else
			{
				OutwardBadgeNormal = (CanonicalNormal.Y > 0.0) ? -CanonicalNormal : CanonicalNormal;
			}

			const FVector2D P1Raw = FMath::Lerp(SourceCenter, TargetCenter, 0.30) + CanonicalNormal * (LaneOffset * 1.6);
			const FVector2D P2Raw = FMath::Lerp(SourceCenter, TargetCenter, 0.70) + CanonicalNormal * (LaneOffset * 1.6);

			P0Graph = ClipRayToBoxBorder(SourceBox, P1Raw - SourceCenter);
			P3Graph = ClipRayToBoxBorder(TargetBox, P2Raw - TargetCenter);

			const double DirectDist = FVector2D::Distance(P0Graph, P3Graph);
			const double Span = FMath::Max(24.0, DirectDist * 0.35);

			FVector2D StartDir = (P1Raw - P0Graph).GetSafeNormal();
			if (StartDir.IsNearlyZero())
			{
				StartDir = (TargetCenter - SourceCenter).GetSafeNormal();
			}
			FVector2D EndDir = (P2Raw - P3Graph).GetSafeNormal();
			if (EndDir.IsNearlyZero())
			{
				EndDir = (SourceCenter - TargetCenter).GetSafeNormal();
			}

			P1Graph = P0Graph + StartDir * Span;
			P2Graph = P3Graph + EndDir * Span;
		}

		Geo.P0 = GraphToLocalPos(P0Graph, Pan, Zoom);
		Geo.P1 = GraphToLocalPos(P1Graph, Pan, Zoom);
		Geo.P2 = GraphToLocalPos(P2Graph, Pan, Zoom);
		Geo.P3 = GraphToLocalPos(P3Graph, Pan, Zoom);

		FVector2D EndTangent = EvaluateCubicBezierTangent(Geo.P0, Geo.P1, Geo.P2, Geo.P3, 1.0f).GetSafeNormal();
		if (EndTangent.IsNearlyZero())
		{
			EndTangent = (Geo.P3 - Geo.P0).GetSafeNormal();
		}
		if (EndTangent.IsNearlyZero())
		{
			EndTangent = FVector2D(1.0, 0.0);
		}
		const FVector2D EndPerp(-EndTangent.Y, EndTangent.X);

		Geo.ArrowTip = Geo.P3;
		const FVector2D ArrowBaseCenter = Geo.P3 - EndTangent * ArrowLength;
		Geo.ArrowBaseLeft = ArrowBaseCenter + EndPerp * ArrowHalfWidth;
		Geo.ArrowBaseRight = ArrowBaseCenter - EndPerp * ArrowHalfWidth;
		Geo.CurveEnd = Geo.P3 - EndTangent * (ArrowLength * 0.85f);

		if (bShowBadges && !Geo.BadgeText.IsEmpty())
		{
			const FVector2D Midpoint = EvaluateCubicBezier(Geo.P0, Geo.P1, Geo.P2, Geo.P3, 0.5f);
			const FVector2D BadgeCenter = Midpoint + OutwardBadgeNormal * BadgeOffsetPx;

			const FVector2D TextSize = MeasureBadgeTextFn(Geo.BadgeText);
			const FVector2D PillSize(
				FMath::Max(18.0, TextSize.X + BadgePadX * 2.0),
				FMath::Max(14.0, TextSize.Y + BadgePadY * 2.0));
			Geo.BadgeRect = FBox2D(BadgeCenter - PillSize * 0.5, BadgeCenter + PillSize * 0.5);
			Geo.bHasBadge = true;
		}

		Result.Add(MoveTemp(Geo));
	}

	return Result;
}

FFluxPrimeGraphEdgeId FFluxPrimeStateGraphGeometry::HitTestEdges(
	const FVector2D& LocalPosition,
	TConstArrayView<FFluxPrimeGraphEdgeGeometry> Edges,
	const float ThresholdPx)
{
	FFluxPrimeGraphEdgeId BestEdge;
	float BestDistance = ThresholdPx;

	for (const FFluxPrimeGraphEdgeGeometry& Edge : Edges)
	{
		if (!Edge.Id.IsValid())
		{
			continue;
		}

		if (Edge.bHasBadge && Edge.BadgeRect.ExpandBy(2.0).IsInside(LocalPosition))
		{
			return Edge.Id;
		}

		if (PointInTriangle2D(LocalPosition, Edge.ArrowTip, Edge.ArrowBaseLeft, Edge.ArrowBaseRight))
		{
			return Edge.Id;
		}

		FVector2D Prev = Edge.P0;
		for (int32 Step = 1; Step <= BezierSampleSteps; ++Step)
		{
			const float T = static_cast<float>(Step) / static_cast<float>(BezierSampleSteps);
			const FVector2D Curr = EvaluateCubicBezier(Edge.P0, Edge.P1, Edge.P2, Edge.P3, T);
			const float Dist = PointToSegmentDistance2D(LocalPosition, Prev, Curr);
			if (Dist <= BestDistance)
			{
				BestDistance = Dist;
				BestEdge = Edge.Id;
			}
			Prev = Curr;
		}
	}

	return BestEdge;
}

void FFluxPrimeStateGraphGeometry::SanitizeSelection(
	const int32 NumStates,
	TFunctionRef<int32(int32)> NumTransitionsForState,
	int32& InOutSelectedState,
	int32& InOutSelectedFragment,
	FFluxPrimeGraphEdgeId& InOutHoveredEdge)
{
	if (InOutSelectedState < 0 || InOutSelectedState >= NumStates)
	{
		InOutSelectedState = INDEX_NONE;
		InOutSelectedFragment = INDEX_NONE;
	}
	else if (InOutSelectedFragment != INDEX_NONE)
	{
		const int32 NumTransitions = NumTransitionsForState(InOutSelectedState);
		if (InOutSelectedFragment < 0 || InOutSelectedFragment >= NumTransitions)
		{
			InOutSelectedFragment = INDEX_NONE;
		}
	}

	if (InOutHoveredEdge.IsValid())
	{
		if (InOutHoveredEdge.StateIndex < 0 || InOutHoveredEdge.StateIndex >= NumStates ||
			InOutHoveredEdge.FragmentIndex < 0 ||
			InOutHoveredEdge.FragmentIndex >= NumTransitionsForState(InOutHoveredEdge.StateIndex))
		{
			InOutHoveredEdge = FFluxPrimeGraphEdgeId();
		}
	}
}
