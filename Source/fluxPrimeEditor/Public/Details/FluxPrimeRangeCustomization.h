// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Data/FluxPrimeRangeTypes.h"
#include "IPropertyTypeCustomization.h"

class IPropertyHandle;

/** Parsed numeric limits and spin delta read from owning FProperty metadata. */
template<typename NumericType>
struct FFluxPrimeRangeEditLimits
{
	TOptional<NumericType> ClampMin;
	TOptional<NumericType> ClampMax;
	TOptional<NumericType> UIMin;
	TOptional<NumericType> UIMax;
	NumericType Delta = static_cast<NumericType>(1);

	NumericType Clamp(const NumericType Value) const
	{
		NumericType Result = Value;
		if (ClampMin.IsSet() && Result < ClampMin.GetValue())
		{
			Result = ClampMin.GetValue();
		}
		if (ClampMax.IsSet() && Result > ClampMax.GetValue())
		{
			Result = ClampMax.GetValue();
		}
		return Result;
	}
};

/**
 * Compact single-row inline Min - Max SpinBox customization with an editor-only Lock toggle
 * for FFluxPrimeIntRange. Zero runtime footprint on FFluxPrimeIntRange.
 */
class FLUXPRIMEEDITOR_API FFluxPrimeIntRangeCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	static FFluxPrimeRangeEditLimits<int32> ParseLimits(const IPropertyHandle& Handle);
	static bool ComputeInitialLockedState(TConstArrayView<FFluxPrimeIntRange> Values);
	static FFluxPrimeIntRange ApplyMinEdit(const FFluxPrimeIntRange& Current, int32 NewMin,
		bool bLocked, const FFluxPrimeRangeEditLimits<int32>& Limits);
	static FFluxPrimeIntRange ApplyMaxEdit(const FFluxPrimeIntRange& Current, int32 NewMax,
		bool bLocked, const FFluxPrimeRangeEditLimits<int32>& Limits);
	static FText FormatStatusText(bool bHasMultipleValues, bool bIsFixed);

	virtual ~FFluxPrimeIntRangeCustomization() override;

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;

	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle,
		IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;

private:
	TOptional<int32> GetMinValue() const;
	TOptional<int32> GetMaxValue() const;
	void HandleBeginSliderMovement();
	void HandleEndSliderMovement(int32 FinalValue);
	void HandleMinChanged(int32 NewValue);
	void HandleMinCommitted(int32 NewValue, ETextCommit::Type CommitType);
	void HandleMaxChanged(int32 NewValue);
	void HandleMaxCommitted(int32 NewValue, ETextCommit::Type CommitType);
	FReply HandleToggleLock();
	void ApplyEditToAllInstances(TFunctionRef<FFluxPrimeIntRange(const FFluxPrimeIntRange&)> Mutator,
		EPropertyChangeType::Type ChangeType, bool bOpenTransaction, const FText& TransactionLabel);

	FText GetStatusText() const;
	FText GetStatusToolTip() const;
	FSlateColor GetStatusColor() const;
	const FSlateBrush* GetLockIcon() const;
	FText GetLockToolTip() const;
	void EvaluateSelectionState(bool& OutHasMultiple, bool& OutAllFixed) const;

	TSharedPtr<IPropertyHandle> PropertyHandle;
	TSharedPtr<IPropertyHandle> MinHandle;
	TSharedPtr<IPropertyHandle> MaxHandle;
	FFluxPrimeRangeEditLimits<int32> Limits;
	bool bIsLocked = true;
	bool bIsSliderDragging = false;
};

/**
 * Compact single-row inline Min - Max SpinBox customization with an editor-only Lock toggle
 * for FFluxPrimeFloatRange. Zero runtime footprint on FFluxPrimeFloatRange.
 */
class FLUXPRIMEEDITOR_API FFluxPrimeFloatRangeCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	static FFluxPrimeRangeEditLimits<float> ParseLimits(const IPropertyHandle& Handle);
	static bool ComputeInitialLockedState(TConstArrayView<FFluxPrimeFloatRange> Values);
	static FFluxPrimeFloatRange ApplyMinEdit(const FFluxPrimeFloatRange& Current, float NewMin,
		bool bLocked, const FFluxPrimeRangeEditLimits<float>& Limits);
	static FFluxPrimeFloatRange ApplyMaxEdit(const FFluxPrimeFloatRange& Current, float NewMax,
		bool bLocked, const FFluxPrimeRangeEditLimits<float>& Limits);
	static FText FormatStatusText(bool bHasMultipleValues, bool bIsFixed);

	virtual ~FFluxPrimeFloatRangeCustomization() override;

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;

	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle,
		IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;

private:
	TOptional<float> GetMinValue() const;
	TOptional<float> GetMaxValue() const;
	void HandleBeginSliderMovement();
	void HandleEndSliderMovement(float FinalValue);
	void HandleMinChanged(float NewValue);
	void HandleMinCommitted(float NewValue, ETextCommit::Type CommitType);
	void HandleMaxChanged(float NewValue);
	void HandleMaxCommitted(float NewValue, ETextCommit::Type CommitType);
	FReply HandleToggleLock();
	void ApplyEditToAllInstances(TFunctionRef<FFluxPrimeFloatRange(const FFluxPrimeFloatRange&)> Mutator,
		EPropertyChangeType::Type ChangeType, bool bOpenTransaction, const FText& TransactionLabel);

	FText GetStatusText() const;
	FText GetStatusToolTip() const;
	FSlateColor GetStatusColor() const;
	const FSlateBrush* GetLockIcon() const;
	FText GetLockToolTip() const;
	void EvaluateSelectionState(bool& OutHasMultiple, bool& OutAllFixed) const;

	TSharedPtr<IPropertyHandle> PropertyHandle;
	TSharedPtr<IPropertyHandle> MinHandle;
	TSharedPtr<IPropertyHandle> MaxHandle;
	FFluxPrimeRangeEditLimits<float> Limits;
	bool bIsLocked = true;
	bool bIsSliderDragging = false;
};
