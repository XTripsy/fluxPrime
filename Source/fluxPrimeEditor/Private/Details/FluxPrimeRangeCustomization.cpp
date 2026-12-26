// Copyright Epic Games, Inc. All Rights Reserved.

#include "Details/FluxPrimeRangeCustomization.h"

#include "DetailWidgetRow.h"
#include "Editor.h"
#include "IDetailChildrenBuilder.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FluxPrimeRangeCustomization"

namespace
{
	bool TryReadMetaString(const IPropertyHandle& Handle, const FName Key, FString& OutValue)
	{
		if (Handle.HasMetaData(Key))
		{
			OutValue = Handle.GetMetaData(Key);
			return !OutValue.IsEmpty();
		}
		if (const FProperty* Prop = Handle.GetProperty())
		{
			if (Prop->HasMetaData(Key))
			{
				OutValue = Prop->GetMetaData(Key);
				return !OutValue.IsEmpty();
			}
		}
		return false;
	}

	TOptional<int32> ParseIntMeta(const IPropertyHandle& Handle, const FName Key)
	{
		FString Raw;
		if (TryReadMetaString(Handle, Key, Raw))
		{
			int32 Parsed = 0;
			if (LexTryParseString(Parsed, *Raw))
			{
				return Parsed;
			}
		}
		return TOptional<int32>();
	}

	TOptional<float> ParseFloatMeta(const IPropertyHandle& Handle, const FName Key)
	{
		FString Raw;
		if (TryReadMetaString(Handle, Key, Raw))
		{
			float Parsed = 0.0f;
			if (LexTryParseString(Parsed, *Raw) && FMath::IsFinite(Parsed))
			{
				return Parsed;
			}
		}
		return TOptional<float>();
	}
}

// ============================================================================
// FFluxPrimeIntRangeCustomization
// ============================================================================

TSharedRef<IPropertyTypeCustomization> FFluxPrimeIntRangeCustomization::MakeInstance()
{
	return MakeShared<FFluxPrimeIntRangeCustomization>();
}

FFluxPrimeRangeEditLimits<int32> FFluxPrimeIntRangeCustomization::ParseLimits(const IPropertyHandle& Handle)
{
	FFluxPrimeRangeEditLimits<int32> Result;
	Result.ClampMin = ParseIntMeta(Handle, TEXT("ClampMin"));
	Result.ClampMax = ParseIntMeta(Handle, TEXT("ClampMax"));
	Result.UIMin = ParseIntMeta(Handle, TEXT("UIMin"));
	Result.UIMax = ParseIntMeta(Handle, TEXT("UIMax"));

	if (!Result.UIMin.IsSet())
	{
		Result.UIMin = Result.ClampMin;
	}
	if (!Result.UIMax.IsSet())
	{
		Result.UIMax = Result.ClampMax;
	}

	const TOptional<int32> ParsedDelta = ParseIntMeta(Handle, TEXT("Delta"));
	Result.Delta = (ParsedDelta.IsSet() && ParsedDelta.GetValue() > 0) ? ParsedDelta.GetValue() : 1;
	return Result;
}

bool FFluxPrimeIntRangeCustomization::ComputeInitialLockedState(TConstArrayView<FFluxPrimeIntRange> Values)
{
	if (Values.IsEmpty())
	{
		return true;
	}

	for (const FFluxPrimeIntRange& Value : Values)
	{
		if (Value.Min != Value.Max)
		{
			return false;
		}
	}
	return true;
}

FFluxPrimeIntRange FFluxPrimeIntRangeCustomization::ApplyMinEdit(const FFluxPrimeIntRange& Current,
	const int32 NewMin, const bool bLocked, const FFluxPrimeRangeEditLimits<int32>& InLimits)
{
	const int32 ClampedMin = InLimits.Clamp(NewMin);
	if (bLocked)
	{
		return FFluxPrimeIntRange(ClampedMin, ClampedMin);
	}

	const int32 ClampedCurrentMax = InLimits.Clamp(Current.Max);
	const int32 NewMax = FMath::Max(ClampedCurrentMax, ClampedMin);
	return FFluxPrimeIntRange(ClampedMin, NewMax);
}

FFluxPrimeIntRange FFluxPrimeIntRangeCustomization::ApplyMaxEdit(const FFluxPrimeIntRange& Current,
	const int32 NewMax, const bool bLocked, const FFluxPrimeRangeEditLimits<int32>& InLimits)
{
	const int32 ClampedMax = InLimits.Clamp(NewMax);
	if (bLocked)
	{
		return FFluxPrimeIntRange(ClampedMax, ClampedMax);
	}

	const int32 ClampedCurrentMin = InLimits.Clamp(Current.Min);
	const int32 NewMin = FMath::Min(ClampedCurrentMin, ClampedMax);
	return FFluxPrimeIntRange(NewMin, ClampedMax);
}

FText FFluxPrimeIntRangeCustomization::FormatStatusText(const bool bHasMultipleValues, const bool bIsFixed)
{
	if (bHasMultipleValues)
	{
		return LOCTEXT("RangeStatusMultiple", "Multiple");
	}
	return bIsFixed
		? LOCTEXT("RangeStatusFixed", "Fixed")
		: LOCTEXT("RangeStatusRandom", "Random");
}

FFluxPrimeIntRangeCustomization::~FFluxPrimeIntRangeCustomization()
{
	if (bIsSliderDragging && GEditor)
	{
		GEditor->EndTransaction();
		bIsSliderDragging = false;
	}
}

void FFluxPrimeIntRangeCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle,
	FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	PropertyHandle = InPropertyHandle;
	MinHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FFluxPrimeIntRange, Min));
	MaxHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FFluxPrimeIntRange, Max));
	Limits = ParseLimits(*InPropertyHandle);

	TArray<const void*> RawData;
	InPropertyHandle->AccessRawData(RawData);
	TArray<FFluxPrimeIntRange> InitialValues;
	InitialValues.Reserve(RawData.Num());
	for (const void* RawPtr : RawData)
	{
		if (RawPtr)
		{
			InitialValues.Add(*static_cast<const FFluxPrimeIntRange*>(RawPtr));
		}
	}
	bIsLocked = ComputeInitialLockedState(InitialValues);

	const FSlateFontInfo RegularFont = CustomizationUtils.GetRegularFont();

	HeaderRow
		.NameContent()
		[
			InPropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		.MinDesiredWidth(260.0f)
		.MaxDesiredWidth(480.0f)
		.HAlign(HAlign_Fill)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("MinLabel", "Min"))
				.Font(RegularFont)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SNumericEntryBox<int32>)
				.Font(RegularFont)
				.AllowSpin(true)
				.Delta(Limits.Delta)
				.MinValue(Limits.ClampMin)
				.MaxValue(Limits.ClampMax)
				.MinSliderValue(Limits.UIMin)
				.MaxSliderValue(Limits.UIMax)
				.UndeterminedString(LOCTEXT("MultipleValues", "Multiple"))
				.Value(this, &FFluxPrimeIntRangeCustomization::GetMinValue)
				.OnBeginSliderMovement(this, &FFluxPrimeIntRangeCustomization::HandleBeginSliderMovement)
				.OnEndSliderMovement(this, &FFluxPrimeIntRangeCustomization::HandleEndSliderMovement)
				.OnValueChanged(this, &FFluxPrimeIntRangeCustomization::HandleMinChanged)
				.OnValueCommitted(this, &FFluxPrimeIntRangeCustomization::HandleMinCommitted)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(5.0f, 0.0f, 5.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(TEXT("\u2014")))
				.Font(RegularFont)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("MaxLabel", "Max"))
				.Font(RegularFont)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SNumericEntryBox<int32>)
				.Font(RegularFont)
				.AllowSpin(true)
				.Delta(Limits.Delta)
				.MinValue(Limits.ClampMin)
				.MaxValue(Limits.ClampMax)
				.MinSliderValue(Limits.UIMin)
				.MaxSliderValue(Limits.UIMax)
				.UndeterminedString(LOCTEXT("MultipleValues", "Multiple"))
				.IsEnabled_Lambda([this]() { return !bIsLocked; })
				.Value(this, &FFluxPrimeIntRangeCustomization::GetMaxValue)
				.OnBeginSliderMovement(this, &FFluxPrimeIntRangeCustomization::HandleBeginSliderMovement)
				.OnEndSliderMovement(this, &FFluxPrimeIntRangeCustomization::HandleEndSliderMovement)
				.OnValueChanged(this, &FFluxPrimeIntRangeCustomization::HandleMaxChanged)
				.OnValueCommitted(this, &FFluxPrimeIntRangeCustomization::HandleMaxCommitted)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(5.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), TEXT("HoverHintOnly"))
				.ContentPadding(FMargin(3.0f, 2.0f))
				.OnClicked(this, &FFluxPrimeIntRangeCustomization::HandleToggleLock)
				.ToolTipText(this, &FFluxPrimeIntRangeCustomization::GetLockToolTip)
				[
					SNew(SImage)
					.Image(this, &FFluxPrimeIntRangeCustomization::GetLockIcon)
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(5.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SBox)
				.MinDesiredWidth(46.0f)
				[
					SNew(STextBlock)
					.Text(this, &FFluxPrimeIntRangeCustomization::GetStatusText)
					.ToolTipText(this, &FFluxPrimeIntRangeCustomization::GetStatusToolTip)
					.Font(RegularFont)
					.ColorAndOpacity(this, &FFluxPrimeIntRangeCustomization::GetStatusColor)
				]
			]
		];
}

void FFluxPrimeIntRangeCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle,
	IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	// Intentionally empty: rendered as a single compact inline row without stacked child rows.
}

TOptional<int32> FFluxPrimeIntRangeCustomization::GetMinValue() const
{
	if (!MinHandle.IsValid() || !MinHandle->IsValidHandle())
	{
		return TOptional<int32>();
	}

	int32 Value = 0;
	if (MinHandle->GetValue(Value) == FPropertyAccess::Success)
	{
		return Value;
	}
	return TOptional<int32>();
}

TOptional<int32> FFluxPrimeIntRangeCustomization::GetMaxValue() const
{
	if (bIsLocked)
	{
		return GetMinValue();
	}

	if (!MaxHandle.IsValid() || !MaxHandle->IsValidHandle())
	{
		return TOptional<int32>();
	}

	int32 Value = 0;
	if (MaxHandle->GetValue(Value) == FPropertyAccess::Success)
	{
		return Value;
	}
	return TOptional<int32>();
}

void FFluxPrimeIntRangeCustomization::HandleBeginSliderMovement()
{
	if (GEditor && !bIsSliderDragging)
	{
		GEditor->BeginTransaction(LOCTEXT("EditIntRangeTransaction", "Edit Stat Range"));
		bIsSliderDragging = true;
	}
}

void FFluxPrimeIntRangeCustomization::HandleEndSliderMovement(const int32 FinalValue)
{
	if (PropertyHandle.IsValid() && PropertyHandle->IsValidHandle())
	{
		PropertyHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
		PropertyHandle->NotifyFinishedChangingProperties();
	}

	if (bIsSliderDragging && GEditor)
	{
		GEditor->EndTransaction();
	}
	bIsSliderDragging = false;
}

void FFluxPrimeIntRangeCustomization::HandleMinChanged(const int32 NewValue)
{
	ApplyEditToAllInstances(
		[this, NewValue](const FFluxPrimeIntRange& Current)
		{
			return ApplyMinEdit(Current, NewValue, bIsLocked, Limits);
		},
		EPropertyChangeType::Interactive,
		false,
		LOCTEXT("EditIntRangeMin", "Edit Range Min"));
}

void FFluxPrimeIntRangeCustomization::HandleMinCommitted(const int32 NewValue, const ETextCommit::Type CommitType)
{
	ApplyEditToAllInstances(
		[this, NewValue](const FFluxPrimeIntRange& Current)
		{
			return ApplyMinEdit(Current, NewValue, bIsLocked, Limits);
		},
		EPropertyChangeType::ValueSet,
		!bIsSliderDragging,
		LOCTEXT("EditIntRangeMin", "Edit Range Min"));
}

void FFluxPrimeIntRangeCustomization::HandleMaxChanged(const int32 NewValue)
{
	ApplyEditToAllInstances(
		[this, NewValue](const FFluxPrimeIntRange& Current)
		{
			return ApplyMaxEdit(Current, NewValue, bIsLocked, Limits);
		},
		EPropertyChangeType::Interactive,
		false,
		LOCTEXT("EditIntRangeMax", "Edit Range Max"));
}

void FFluxPrimeIntRangeCustomization::HandleMaxCommitted(const int32 NewValue, const ETextCommit::Type CommitType)
{
	ApplyEditToAllInstances(
		[this, NewValue](const FFluxPrimeIntRange& Current)
		{
			return ApplyMaxEdit(Current, NewValue, bIsLocked, Limits);
		},
		EPropertyChangeType::ValueSet,
		!bIsSliderDragging,
		LOCTEXT("EditIntRangeMax", "Edit Range Max"));
}

FReply FFluxPrimeIntRangeCustomization::HandleToggleLock()
{
	if (bIsLocked)
	{
		bIsLocked = false;
		return FReply::Handled();
	}

	bIsLocked = true;
	ApplyEditToAllInstances(
		[this](const FFluxPrimeIntRange& Current)
		{
			const int32 Snapped = Limits.Clamp(Current.Min);
			return FFluxPrimeIntRange(Snapped, Snapped);
		},
		EPropertyChangeType::ValueSet,
		true,
		LOCTEXT("LockIntRangeTransaction", "Lock Stat Range to Fixed Value"));
	return FReply::Handled();
}

void FFluxPrimeIntRangeCustomization::ApplyEditToAllInstances(
	TFunctionRef<FFluxPrimeIntRange(const FFluxPrimeIntRange&)> Mutator,
	const EPropertyChangeType::Type ChangeType,
	const bool bOpenTransaction,
	const FText& TransactionLabel)
{
	if (!PropertyHandle.IsValid() || !PropertyHandle->IsValidHandle())
	{
		return;
	}

	TArray<void*> RawData;
	PropertyHandle->AccessRawData(RawData);
	if (RawData.IsEmpty())
	{
		return;
	}

	TUniquePtr<FScopedTransaction> Transaction;
	if (bOpenTransaction && GEditor)
	{
		Transaction = MakeUnique<FScopedTransaction>(TransactionLabel);
	}

	PropertyHandle->NotifyPreChange();
	for (void* RawPtr : RawData)
	{
		if (RawPtr)
		{
			FFluxPrimeIntRange& Value = *static_cast<FFluxPrimeIntRange*>(RawPtr);
			Value = Mutator(Value);
		}
	}
	PropertyHandle->NotifyPostChange(ChangeType);
	if (ChangeType == EPropertyChangeType::ValueSet)
	{
		PropertyHandle->NotifyFinishedChangingProperties();
	}
}

void FFluxPrimeIntRangeCustomization::EvaluateSelectionState(bool& OutHasMultiple, bool& OutAllFixed) const
{
	OutHasMultiple = false;
	OutAllFixed = true;

	if (!PropertyHandle.IsValid() || !PropertyHandle->IsValidHandle())
	{
		return;
	}

	TArray<const void*> RawData;
	PropertyHandle->AccessRawData(RawData);

	bool bSawFirst = false;
	FFluxPrimeIntRange First;
	for (const void* RawPtr : RawData)
	{
		if (!RawPtr)
		{
			continue;
		}

		const FFluxPrimeIntRange& Candidate = *static_cast<const FFluxPrimeIntRange*>(RawPtr);
		if (!Candidate.IsFixed())
		{
			OutAllFixed = false;
		}
		if (!bSawFirst)
		{
			First = Candidate;
			bSawFirst = true;
		}
		else if (Candidate != First)
		{
			OutHasMultiple = true;
		}
	}
}

FText FFluxPrimeIntRangeCustomization::GetStatusText() const
{
	bool bHasMultiple = false;
	bool bAllFixed = true;
	EvaluateSelectionState(bHasMultiple, bAllFixed);
	return FormatStatusText(bHasMultiple, bAllFixed);
}

FText FFluxPrimeIntRangeCustomization::GetStatusToolTip() const
{
	bool bHasMultiple = false;
	bool bAllFixed = true;
	EvaluateSelectionState(bHasMultiple, bAllFixed);
	if (bHasMultiple)
	{
		return LOCTEXT("RangeStatusMultipleTip", "Selected assets have differing Min/Max values.");
	}
	return bAllFixed
		? LOCTEXT("RangeStatusFixedTip", "Fixed value (Min == Max): spawns with zero RNG variance.")
		: LOCTEXT("RangeStatusRandomTip", "Random range (Min < Max): rolls once per entity on spawn.");
}

FSlateColor FFluxPrimeIntRangeCustomization::GetStatusColor() const
{
	bool bHasMultiple = false;
	bool bAllFixed = true;
	EvaluateSelectionState(bHasMultiple, bAllFixed);
	if (bHasMultiple || bAllFixed)
	{
		return FSlateColor::UseSubduedForeground();
	}
	return FSlateColor::UseForeground();
}

const FSlateBrush* FFluxPrimeIntRangeCustomization::GetLockIcon() const
{
	return FAppStyle::GetBrush(bIsLocked ? TEXT("Icons.Lock") : TEXT("Icons.Unlock"));
}

FText FFluxPrimeIntRangeCustomization::GetLockToolTip() const
{
	return bIsLocked
		? LOCTEXT("UnlockRangeTip", "Locked (Fixed): editing Min updates Max. Click to unlock independent Min/Max range.")
		: LOCTEXT("LockRangeTip", "Unlocked (Range): edit Min and Max independently. Click to snap Max = Min and lock.");
}

// ============================================================================
// FFluxPrimeFloatRangeCustomization
// ============================================================================

TSharedRef<IPropertyTypeCustomization> FFluxPrimeFloatRangeCustomization::MakeInstance()
{
	return MakeShared<FFluxPrimeFloatRangeCustomization>();
}

FFluxPrimeRangeEditLimits<float> FFluxPrimeFloatRangeCustomization::ParseLimits(const IPropertyHandle& Handle)
{
	FFluxPrimeRangeEditLimits<float> Result;
	Result.ClampMin = ParseFloatMeta(Handle, TEXT("ClampMin"));
	Result.ClampMax = ParseFloatMeta(Handle, TEXT("ClampMax"));
	Result.UIMin = ParseFloatMeta(Handle, TEXT("UIMin"));
	Result.UIMax = ParseFloatMeta(Handle, TEXT("UIMax"));

	if (!Result.UIMin.IsSet())
	{
		Result.UIMin = Result.ClampMin;
	}
	if (!Result.UIMax.IsSet())
	{
		Result.UIMax = Result.ClampMax;
	}

	const TOptional<float> ParsedDelta = ParseFloatMeta(Handle, TEXT("Delta"));
	Result.Delta = (ParsedDelta.IsSet() && ParsedDelta.GetValue() > 0.0f) ? ParsedDelta.GetValue() : 0.1f;
	return Result;
}

bool FFluxPrimeFloatRangeCustomization::ComputeInitialLockedState(TConstArrayView<FFluxPrimeFloatRange> Values)
{
	if (Values.IsEmpty())
	{
		return true;
	}

	for (const FFluxPrimeFloatRange& Value : Values)
	{
		if (!FMath::IsNearlyEqual(Value.Min, Value.Max))
		{
			return false;
		}
	}
	return true;
}

FFluxPrimeFloatRange FFluxPrimeFloatRangeCustomization::ApplyMinEdit(const FFluxPrimeFloatRange& Current,
	const float NewMin, const bool bLocked, const FFluxPrimeRangeEditLimits<float>& InLimits)
{
	const float SafeMin = FMath::IsFinite(NewMin) ? NewMin : 0.0f;
	const float ClampedMin = InLimits.Clamp(SafeMin);
	if (bLocked)
	{
		return FFluxPrimeFloatRange(ClampedMin, ClampedMin);
	}

	const float SafeCurrentMax = FMath::IsFinite(Current.Max) ? Current.Max : ClampedMin;
	const float ClampedCurrentMax = InLimits.Clamp(SafeCurrentMax);
	const float NewMax = FMath::Max(ClampedCurrentMax, ClampedMin);
	return FFluxPrimeFloatRange(ClampedMin, NewMax);
}

FFluxPrimeFloatRange FFluxPrimeFloatRangeCustomization::ApplyMaxEdit(const FFluxPrimeFloatRange& Current,
	const float NewMax, const bool bLocked, const FFluxPrimeRangeEditLimits<float>& InLimits)
{
	const float SafeMax = FMath::IsFinite(NewMax) ? NewMax : 0.0f;
	const float ClampedMax = InLimits.Clamp(SafeMax);
	if (bLocked)
	{
		return FFluxPrimeFloatRange(ClampedMax, ClampedMax);
	}

	const float SafeCurrentMin = FMath::IsFinite(Current.Min) ? Current.Min : ClampedMax;
	const float ClampedCurrentMin = InLimits.Clamp(SafeCurrentMin);
	const float NewMin = FMath::Min(ClampedCurrentMin, ClampedMax);
	return FFluxPrimeFloatRange(NewMin, ClampedMax);
}

FText FFluxPrimeFloatRangeCustomization::FormatStatusText(const bool bHasMultipleValues, const bool bIsFixed)
{
	return FFluxPrimeIntRangeCustomization::FormatStatusText(bHasMultipleValues, bIsFixed);
}

FFluxPrimeFloatRangeCustomization::~FFluxPrimeFloatRangeCustomization()
{
	if (bIsSliderDragging && GEditor)
	{
		GEditor->EndTransaction();
		bIsSliderDragging = false;
	}
}

void FFluxPrimeFloatRangeCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle,
	FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	PropertyHandle = InPropertyHandle;
	MinHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FFluxPrimeFloatRange, Min));
	MaxHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FFluxPrimeFloatRange, Max));
	Limits = ParseLimits(*InPropertyHandle);

	TArray<const void*> RawData;
	InPropertyHandle->AccessRawData(RawData);
	TArray<FFluxPrimeFloatRange> InitialValues;
	InitialValues.Reserve(RawData.Num());
	for (const void* RawPtr : RawData)
	{
		if (RawPtr)
		{
			InitialValues.Add(*static_cast<const FFluxPrimeFloatRange*>(RawPtr));
		}
	}
	bIsLocked = ComputeInitialLockedState(InitialValues);

	const FSlateFontInfo RegularFont = CustomizationUtils.GetRegularFont();

	HeaderRow
		.NameContent()
		[
			InPropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		.MinDesiredWidth(260.0f)
		.MaxDesiredWidth(480.0f)
		.HAlign(HAlign_Fill)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("MinLabel", "Min"))
				.Font(RegularFont)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SNumericEntryBox<float>)
				.Font(RegularFont)
				.AllowSpin(true)
				.Delta(Limits.Delta)
				.MinValue(Limits.ClampMin)
				.MaxValue(Limits.ClampMax)
				.MinSliderValue(Limits.UIMin)
				.MaxSliderValue(Limits.UIMax)
				.UndeterminedString(LOCTEXT("MultipleValues", "Multiple"))
				.Value(this, &FFluxPrimeFloatRangeCustomization::GetMinValue)
				.OnBeginSliderMovement(this, &FFluxPrimeFloatRangeCustomization::HandleBeginSliderMovement)
				.OnEndSliderMovement(this, &FFluxPrimeFloatRangeCustomization::HandleEndSliderMovement)
				.OnValueChanged(this, &FFluxPrimeFloatRangeCustomization::HandleMinChanged)
				.OnValueCommitted(this, &FFluxPrimeFloatRangeCustomization::HandleMinCommitted)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(5.0f, 0.0f, 5.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(TEXT("\u2014")))
				.Font(RegularFont)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("MaxLabel", "Max"))
				.Font(RegularFont)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SNumericEntryBox<float>)
				.Font(RegularFont)
				.AllowSpin(true)
				.Delta(Limits.Delta)
				.MinValue(Limits.ClampMin)
				.MaxValue(Limits.ClampMax)
				.MinSliderValue(Limits.UIMin)
				.MaxSliderValue(Limits.UIMax)
				.UndeterminedString(LOCTEXT("MultipleValues", "Multiple"))
				.IsEnabled_Lambda([this]() { return !bIsLocked; })
				.Value(this, &FFluxPrimeFloatRangeCustomization::GetMaxValue)
				.OnBeginSliderMovement(this, &FFluxPrimeFloatRangeCustomization::HandleBeginSliderMovement)
				.OnEndSliderMovement(this, &FFluxPrimeFloatRangeCustomization::HandleEndSliderMovement)
				.OnValueChanged(this, &FFluxPrimeFloatRangeCustomization::HandleMaxChanged)
				.OnValueCommitted(this, &FFluxPrimeFloatRangeCustomization::HandleMaxCommitted)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(5.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), TEXT("HoverHintOnly"))
				.ContentPadding(FMargin(3.0f, 2.0f))
				.OnClicked(this, &FFluxPrimeFloatRangeCustomization::HandleToggleLock)
				.ToolTipText(this, &FFluxPrimeFloatRangeCustomization::GetLockToolTip)
				[
					SNew(SImage)
					.Image(this, &FFluxPrimeFloatRangeCustomization::GetLockIcon)
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(5.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SBox)
				.MinDesiredWidth(46.0f)
				[
					SNew(STextBlock)
					.Text(this, &FFluxPrimeFloatRangeCustomization::GetStatusText)
					.ToolTipText(this, &FFluxPrimeFloatRangeCustomization::GetStatusToolTip)
					.Font(RegularFont)
					.ColorAndOpacity(this, &FFluxPrimeFloatRangeCustomization::GetStatusColor)
				]
			]
		];
}

void FFluxPrimeFloatRangeCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle,
	IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	// Intentionally empty: rendered as a single compact inline row without stacked child rows.
}

TOptional<float> FFluxPrimeFloatRangeCustomization::GetMinValue() const
{
	if (!MinHandle.IsValid() || !MinHandle->IsValidHandle())
	{
		return TOptional<float>();
	}

	float Value = 0.0f;
	if (MinHandle->GetValue(Value) == FPropertyAccess::Success)
	{
		return Value;
	}
	return TOptional<float>();
}

TOptional<float> FFluxPrimeFloatRangeCustomization::GetMaxValue() const
{
	if (bIsLocked)
	{
		return GetMinValue();
	}

	if (!MaxHandle.IsValid() || !MaxHandle->IsValidHandle())
	{
		return TOptional<float>();
	}

	float Value = 0.0f;
	if (MaxHandle->GetValue(Value) == FPropertyAccess::Success)
	{
		return Value;
	}
	return TOptional<float>();
}

void FFluxPrimeFloatRangeCustomization::HandleBeginSliderMovement()
{
	if (GEditor && !bIsSliderDragging)
	{
		GEditor->BeginTransaction(LOCTEXT("EditFloatRangeTransaction", "Edit Stat Range"));
		bIsSliderDragging = true;
	}
}

void FFluxPrimeFloatRangeCustomization::HandleEndSliderMovement(const float FinalValue)
{
	if (PropertyHandle.IsValid() && PropertyHandle->IsValidHandle())
	{
		PropertyHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
		PropertyHandle->NotifyFinishedChangingProperties();
	}

	if (bIsSliderDragging && GEditor)
	{
		GEditor->EndTransaction();
	}
	bIsSliderDragging = false;
}

void FFluxPrimeFloatRangeCustomization::HandleMinChanged(const float NewValue)
{
	ApplyEditToAllInstances(
		[this, NewValue](const FFluxPrimeFloatRange& Current)
		{
			return ApplyMinEdit(Current, NewValue, bIsLocked, Limits);
		},
		EPropertyChangeType::Interactive,
		false,
		LOCTEXT("EditFloatRangeMin", "Edit Range Min"));
}

void FFluxPrimeFloatRangeCustomization::HandleMinCommitted(const float NewValue, const ETextCommit::Type CommitType)
{
	ApplyEditToAllInstances(
		[this, NewValue](const FFluxPrimeFloatRange& Current)
		{
			return ApplyMinEdit(Current, NewValue, bIsLocked, Limits);
		},
		EPropertyChangeType::ValueSet,
		!bIsSliderDragging,
		LOCTEXT("EditFloatRangeMin", "Edit Range Min"));
}

void FFluxPrimeFloatRangeCustomization::HandleMaxChanged(const float NewValue)
{
	ApplyEditToAllInstances(
		[this, NewValue](const FFluxPrimeFloatRange& Current)
		{
			return ApplyMaxEdit(Current, NewValue, bIsLocked, Limits);
		},
		EPropertyChangeType::Interactive,
		false,
		LOCTEXT("EditFloatRangeMax", "Edit Range Max"));
}

void FFluxPrimeFloatRangeCustomization::HandleMaxCommitted(const float NewValue, const ETextCommit::Type CommitType)
{
	ApplyEditToAllInstances(
		[this, NewValue](const FFluxPrimeFloatRange& Current)
		{
			return ApplyMaxEdit(Current, NewValue, bIsLocked, Limits);
		},
		EPropertyChangeType::ValueSet,
		!bIsSliderDragging,
		LOCTEXT("EditFloatRangeMax", "Edit Range Max"));
}

FReply FFluxPrimeFloatRangeCustomization::HandleToggleLock()
{
	if (bIsLocked)
	{
		bIsLocked = false;
		return FReply::Handled();
	}

	bIsLocked = true;
	ApplyEditToAllInstances(
		[this](const FFluxPrimeFloatRange& Current)
		{
			const float SafeMin = FMath::IsFinite(Current.Min) ? Current.Min : 0.0f;
			const float Snapped = Limits.Clamp(SafeMin);
			return FFluxPrimeFloatRange(Snapped, Snapped);
		},
		EPropertyChangeType::ValueSet,
		true,
		LOCTEXT("LockFloatRangeTransaction", "Lock Stat Range to Fixed Value"));
	return FReply::Handled();
}

void FFluxPrimeFloatRangeCustomization::ApplyEditToAllInstances(
	TFunctionRef<FFluxPrimeFloatRange(const FFluxPrimeFloatRange&)> Mutator,
	const EPropertyChangeType::Type ChangeType,
	const bool bOpenTransaction,
	const FText& TransactionLabel)
{
	if (!PropertyHandle.IsValid() || !PropertyHandle->IsValidHandle())
	{
		return;
	}

	TArray<void*> RawData;
	PropertyHandle->AccessRawData(RawData);
	if (RawData.IsEmpty())
	{
		return;
	}

	TUniquePtr<FScopedTransaction> Transaction;
	if (bOpenTransaction && GEditor)
	{
		Transaction = MakeUnique<FScopedTransaction>(TransactionLabel);
	}

	PropertyHandle->NotifyPreChange();
	for (void* RawPtr : RawData)
	{
		if (RawPtr)
		{
			FFluxPrimeFloatRange& Value = *static_cast<FFluxPrimeFloatRange*>(RawPtr);
			Value = Mutator(Value);
		}
	}
	PropertyHandle->NotifyPostChange(ChangeType);
	if (ChangeType == EPropertyChangeType::ValueSet)
	{
		PropertyHandle->NotifyFinishedChangingProperties();
	}
}

void FFluxPrimeFloatRangeCustomization::EvaluateSelectionState(bool& OutHasMultiple, bool& OutAllFixed) const
{
	OutHasMultiple = false;
	OutAllFixed = true;

	if (!PropertyHandle.IsValid() || !PropertyHandle->IsValidHandle())
	{
		return;
	}

	TArray<const void*> RawData;
	PropertyHandle->AccessRawData(RawData);

	bool bSawFirst = false;
	FFluxPrimeFloatRange First;
	for (const void* RawPtr : RawData)
	{
		if (!RawPtr)
		{
			continue;
		}

		const FFluxPrimeFloatRange& Candidate = *static_cast<const FFluxPrimeFloatRange*>(RawPtr);
		if (!Candidate.IsFixed())
		{
			OutAllFixed = false;
		}
		if (!bSawFirst)
		{
			First = Candidate;
			bSawFirst = true;
		}
		else if (Candidate != First)
		{
			OutHasMultiple = true;
		}
	}
}

FText FFluxPrimeFloatRangeCustomization::GetStatusText() const
{
	bool bHasMultiple = false;
	bool bAllFixed = true;
	EvaluateSelectionState(bHasMultiple, bAllFixed);
	return FormatStatusText(bHasMultiple, bAllFixed);
}

FText FFluxPrimeFloatRangeCustomization::GetStatusToolTip() const
{
	bool bHasMultiple = false;
	bool bAllFixed = true;
	EvaluateSelectionState(bHasMultiple, bAllFixed);
	if (bHasMultiple)
	{
		return LOCTEXT("RangeStatusMultipleTip", "Selected assets have differing Min/Max values.");
	}
	return bAllFixed
		? LOCTEXT("RangeStatusFixedTip", "Fixed value (Min == Max): spawns with zero RNG variance.")
		: LOCTEXT("RangeStatusRandomTip", "Random range (Min < Max): rolls once per entity on spawn.");
}

FSlateColor FFluxPrimeFloatRangeCustomization::GetStatusColor() const
{
	bool bHasMultiple = false;
	bool bAllFixed = true;
	EvaluateSelectionState(bHasMultiple, bAllFixed);
	if (bHasMultiple || bAllFixed)
	{
		return FSlateColor::UseSubduedForeground();
	}
	return FSlateColor::UseForeground();
}

const FSlateBrush* FFluxPrimeFloatRangeCustomization::GetLockIcon() const
{
	return FAppStyle::GetBrush(bIsLocked ? TEXT("Icons.Lock") : TEXT("Icons.Unlock"));
}

FText FFluxPrimeFloatRangeCustomization::GetLockToolTip() const
{
	return bIsLocked
		? LOCTEXT("UnlockRangeTip", "Locked (Fixed): editing Min updates Max. Click to unlock independent Min/Max range.")
		: LOCTEXT("LockRangeTip", "Unlocked (Range): edit Min and Max independently. Click to snap Max = Min and lock.");
}

#undef LOCTEXT_NAMESPACE
