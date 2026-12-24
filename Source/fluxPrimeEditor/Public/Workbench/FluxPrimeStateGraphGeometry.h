// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "GameplayTagContainer.h"

/** Semantic zoom LOD bands for the State Machine Graph canvas. */
enum class EFluxPrimeGraphZoomLOD : uint8
{
	/** Zoom < 0.45f: node box + clipped title + curves/arrowheads. */
	Overview,
	/** 0.45f <= Zoom < 0.65f: title only + curves/arrowheads. */
	Compact,
	/** Zoom >= 0.65f: title + subtitle + #index badge pill + curves/arrowheads. */
	Full
};

/** Stable edge identity matching FFluxPrimeStateGraphModel: (StateIndex, FragmentIndex). */
struct FLUXPRIMEEDITOR_API FFluxPrimeGraphEdgeId
{
	bool IsValid() const { return StateIndex != INDEX_NONE && FragmentIndex != INDEX_NONE; }

	bool operator==(const FFluxPrimeGraphEdgeId& Other) const
	{
		return StateIndex == Other.StateIndex && FragmentIndex == Other.FragmentIndex;
	}

	bool operator!=(const FFluxPrimeGraphEdgeId& Other) const
	{
		return !(*this == Other);
	}

	int32 StateIndex = INDEX_NONE;
	int32 FragmentIndex = INDEX_NONE;
};

/** Node rectangle in graph coordinates used as input for edge routing and layout helpers. */
struct FLUXPRIMEEDITOR_API FFluxPrimeGraphNodeRect
{
	int32 StateIndex = INDEX_NONE;
	FGameplayTag StateTag;
	FVector2D Position = FVector2D::ZeroVector;
	FVector2D Size = FVector2D(170.0f, 58.0f);
};

/** Single edge descriptor in graph space prior to lane separation and local-space projection. */
struct FLUXPRIMEEDITOR_API FFluxPrimeGraphEdgeInput
{
	FFluxPrimeGraphEdgeId Id;
	int32 SourceNodeIndex = INDEX_NONE;
	int32 TargetNodeIndex = INDEX_NONE;
	FString BadgeText;
};

/**
 * Computed local/screen-space geometry for one directed transition edge.
 * Shared between OnPaint rendering and mouse hit-testing so visuals and picking always agree.
 */
struct FLUXPRIMEEDITOR_API FFluxPrimeGraphEdgeGeometry
{
	FFluxPrimeGraphEdgeId Id;
	FVector2D P0 = FVector2D::ZeroVector;
	FVector2D P1 = FVector2D::ZeroVector;
	FVector2D P2 = FVector2D::ZeroVector;
	FVector2D P3 = FVector2D::ZeroVector;
	FVector2D CurveEnd = FVector2D::ZeroVector;
	FVector2D ArrowTip = FVector2D::ZeroVector;
	FVector2D ArrowBaseLeft = FVector2D::ZeroVector;
	FVector2D ArrowBaseRight = FVector2D::ZeroVector;
	FBox2D BadgeRect = FBox2D(ForceInit);
	FString BadgeText;
	bool bIsSelfLoop = false;
	bool bHasBadge = false;
};

/**
 * Pure Slate-free geometry, typography, zoom LOD, routing, and hit-testing helpers
 * for SFluxPrimeStateGraphPanel so every visual invariant can be verified headlessly.
 */
struct FLUXPRIMEEDITOR_API FFluxPrimeStateGraphGeometry
{
public:
	static constexpr float MinZoom = 0.3f;
	static constexpr float MaxZoom = 2.5f;
	static constexpr float CompactZoomThreshold = 0.45f;
	static constexpr float FullZoomThreshold = 0.65f;

	static constexpr float MinNodeWidth = 140.0f;
	static constexpr float MaxNodeWidth = 280.0f;
	static constexpr float NodeHeight = 58.0f;
	static constexpr float NodeLeftPadding = 10.0f;
	static constexpr float NodeRightPadding = 16.0f;
	static constexpr float NodeHorizontalPadding = NodeLeftPadding + NodeRightPadding;
	static constexpr float MinColumnGap = 60.0f;
	static constexpr float MinRowGap = 92.0f;

	static constexpr float EdgeHitThresholdPx = 9.0f;
	static constexpr int32 BezierSampleSteps = 24;
	static constexpr float ParallelLaneSpacing = 28.0f;
	static constexpr float SelfLoopBaseHeight = 58.0f;
	static constexpr float SelfLoopLayerStep = 42.0f;
	static constexpr float MinArrowLengthPx = 7.0f;
	static constexpr float MaxArrowLengthPx = 16.0f;

	/** Resolves semantic zoom LOD band for a given Zoom factor. */
	static EFluxPrimeGraphZoomLOD ResolveZoomLOD(float Zoom);

	/** Strips FluxPrime + optional active DomainName prefixes for concise node subtitles. */
	static FString FormatShortStructName(const FString& RawStructName, FName DomainName = NAME_None);

	/** Formats singular/plural arrow counts ("1 arrow" vs "0 arrows" / "2 arrows"). */
	static FString FormatArrowCount(int32 TransitionCount);

	/** Formats the compact node subtitle: "<ShortStruct> | <N arrow(s)>". */
	static FString FormatNodeSubtitle(const FString& RawStructName, int32 TransitionCount, FName DomainName = NAME_None);

	/** Truncates Text with "..." so MeasureWidthFn(Result) <= MaxWidth (when possible). */
	static FString TruncateWithEllipsis(const FString& Text, float MaxWidth,
		TFunctionRef<float(const FString&)> MeasureWidthFn);

	/** Computes clamped graph-space node width from measured title/subtitle widths. */
	static float ComputeNodeWidth(float TitleWidth, float SubtitleWidth);

	/** Computes Auto-Arrange grid spacing (column, row) with guaranteed gaps around the widest/tallest node. */
	static FVector2D ComputeAutoArrangeSpacing(TConstArrayView<FVector2D> NodeSizes);

	/** Converts a graph-space node rect to local/screen-space bounds (exact clip rect for the node). */
	static FBox2D ComputeNodeLocalBounds(const FVector2D& GraphPos, const FVector2D& GraphSize,
		const FVector2D& Pan, float Zoom);

	/** Intersects a ray starting at Box.GetCenter() along OutwardDir with the box border. */
	static FVector2D ClipRayToBoxBorder(const FBox2D& Box, const FVector2D& OutwardDir);

	/** Evaluates a cubic Bezier curve at parameter T in [0, 1]. */
	static FVector2D EvaluateCubicBezier(const FVector2D& P0, const FVector2D& P1,
		const FVector2D& P2, const FVector2D& P3, float T);

	/** Evaluates the unnormalized cubic Bezier derivative dB/dT at parameter T in [0, 1]. */
	static FVector2D EvaluateCubicBezierTangent(const FVector2D& P0, const FVector2D& P1,
		const FVector2D& P2, const FVector2D& P3, float T);

	/** Exact shortest distance from Point to segment [A, B] in 2D. */
	static float PointToSegmentDistance2D(const FVector2D& Point, const FVector2D& A, const FVector2D& B);

	/** Returns true when Point lies inside or on triangle (A, B, C). */
	static bool PointInTriangle2D(const FVector2D& Point, const FVector2D& A,
		const FVector2D& B, const FVector2D& C);

	/**
	 * Builds all directed edge geometries in local/screen space with:
	 * - border-to-border ray-AABB clipping
	 * - perpendicular lane separation for bidirectional and parallel multi-edges
	 * - concentric top arches for multiple self-loops
	 * - tangent-aligned arrowhead triangles and #index badge pill bounds (Full LOD only)
	 */
	static TArray<FFluxPrimeGraphEdgeGeometry> BuildEdgeGeometries(
		TConstArrayView<FFluxPrimeGraphNodeRect> Nodes,
		TConstArrayView<FFluxPrimeGraphEdgeInput> Edges,
		const FVector2D& Pan,
		float Zoom,
		TFunctionRef<FVector2D(const FString&)> MeasureBadgeTextFn);

	/**
	 * Hit-tests local/screen-space mouse coordinates against rendered edge geometries.
	 * Checks badge pills, arrowhead triangles, and sampled Bezier segments within ThresholdPx.
	 */
	static FFluxPrimeGraphEdgeId HitTestEdges(
		const FVector2D& LocalPosition,
		TConstArrayView<FFluxPrimeGraphEdgeGeometry> Edges,
		float ThresholdPx = EdgeHitThresholdPx);

	/** Validates and clamps a selection pair (StateIndex, FragmentIndex) against current state/transition counts. */
	static void SanitizeSelection(int32 NumStates, TFunctionRef<int32(int32)> NumTransitionsForState,
		int32& InOutSelectedState, int32& InOutSelectedFragment, FFluxPrimeGraphEdgeId& InOutHoveredEdge);
};
