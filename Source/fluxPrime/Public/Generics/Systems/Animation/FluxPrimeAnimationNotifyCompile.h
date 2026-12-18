#pragma once

#include "CoreMinimal.h"
#include "Algo/StableSort.h"
#include "Containers/ArrayView.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"

/** One rejected authored notify (or archetype/state) during compilation. */
struct FFluxPrimeAnimationNotifyCompileError
{
	int32 Archetype = INDEX_NONE;
	FGameplayTag StateTag;
	FString Field;
	FString Message;
};

struct FFluxPrimeAnimationNotifyCompileResult
{
	bool bSuccess = false;
	TArray<FFluxPrimeAnimationNotifyCompileError> Errors;
};

/** Compile in slot order, then authored variant order. Publish only a complete table. */
namespace FluxPrimeAnimationNotifyCompile
{
	inline void AddError(FFluxPrimeAnimationNotifyCompileResult& Result, int32 Archetype,
		const FGameplayTag& StateTag, FString Field, FString Message)
	{
		FFluxPrimeAnimationNotifyCompileError& Error = Result.Errors.AddDefaulted_GetRef();
		Error.Archetype = Archetype;
		Error.StateTag = StateTag;
		Error.Field = MoveTemp(Field);
		Error.Message = MoveTemp(Message);
	}

	inline void ValidateBake(const UFluxPrimeAnimationData& Data, int32 Archetype,
		FFluxPrimeAnimationNotifyCompileResult& Result)
	{
		if (!FMath::IsFinite(Data.SampleRate) || Data.SampleRate <= 0.0f)
		{
			AddError(Result, Archetype, {}, TEXT("SampleRate"), TEXT("Expected a finite positive VAT sample rate."));
		}
		if (Data.NumFrames < 1 || Data.NumFrames > MAX_uint16)
		{
			AddError(Result, Archetype, {}, TEXT("NumFrames"),
				FString::Printf(TEXT("Baked VAT frame count %d is outside [1, 65535]."), Data.NumFrames));
		}
		if (Data.Animations.IsEmpty())
		{
			AddError(Result, Archetype, {}, TEXT("Animations"), TEXT("No baked VAT clips."));
		}
		for (int32 Index = 0; Index < Data.Animations.Num(); ++Index)
		{
			const auto& Bake = Data.Animations[Index];
			if (Bake.StartFrame < 0 || Bake.EndFrame < Bake.StartFrame || Bake.EndFrame >= Data.NumFrames)
			{
				AddError(Result, Archetype, {}, FString::Printf(TEXT("Animations[%d]"), Index),
					FString::Printf(TEXT("Invalid baked range [%d, %d] for %d frames."),
						Bake.StartFrame, Bake.EndFrame, Data.NumFrames));
			}
		}
	}

	inline void EmitClip(const FFluxPrimeAnimationVariant& Variant, const FString& Field,
		int32 Archetype, const FGameplayTag& StateTag, const FGetNotifyID& GetNotifyID,
		FFluxPrimeRuntimeAnimationNotifyTable& Table, FFluxPrimeAnimationNotifyCompileResult& Result)
	{
		auto& Clip = Table.FlatClips.AddDefaulted_GetRef();
		Clip.VATIndex = Variant.AnimationIndex;
		Clip.StartFrame = static_cast<uint16>(Variant.AnimationStartFrame);
		Clip.EndFrame = static_cast<uint16>(Variant.AnimationEndFrame);
		auto& Range = Clip.NotifyRange;
		Range.Start = Table.FlatNotifies.Num();
		for (int32 Index = 0; Index < Variant.Notifies.Num(); ++Index)
		{
			const auto& Notify = Variant.Notifies[Index];
			const int32 ID = GetNotifyID.IsSet() && Notify.AnimationNotifyTag.IsValid()
				? GetNotifyID(Notify.AnimationNotifyTag) : INDEX_NONE;
			if (ID < 0)
			{
				AddError(Result, Archetype, StateTag, Field + FString::Printf(TEXT(".Notifies[%d].AnimationNotifyTag"), Index),
					FString::Printf(TEXT("Notify tag '%s' is not registered."), *Notify.AnimationNotifyTag.ToString()));
				continue;
			}
			if (Notify.AnimationNotifyFrame < Clip.StartFrame || Notify.AnimationNotifyFrame > Clip.EndFrame)
			{
				AddError(Result, Archetype, StateTag, Field + FString::Printf(TEXT(".Notifies[%d].AnimationNotifyFrame"), Index),
					FString::Printf(TEXT("Notify frame %d is outside clip [%d, %d]."),
						Notify.AnimationNotifyFrame, Clip.StartFrame, Clip.EndFrame));
				continue;
			}
			auto& Runtime = Table.FlatNotifies.AddDefaulted_GetRef();
			Runtime.AnimationNotifyID = ID;
			Runtime.AnimationNotifyFrame = Notify.AnimationNotifyFrame;
		}
		Range.Count = Table.FlatNotifies.Num() - Range.Start;
		if (Range.Count > 1)
		{
			Algo::StableSort(MakeArrayView(&Table.FlatNotifies[Range.Start], Range.Count),
				[](const FFluxCrowdsRuntimeAnimationNotify& A, const FFluxCrowdsRuntimeAnimationNotify& B)
				{
					return A.AnimationNotifyFrame < B.AnimationNotifyFrame;
				});
		}
	}

	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		const FGetStateID& GetStateID,
		const FGetNotifyID& GetNotifyID,
		int32 GlobalStateCount,
		FFluxPrimeRuntimeAnimationNotifyTable& Out)
	{
		FFluxPrimeAnimationNotifyCompileResult Result;
		Out = FFluxPrimeRuntimeAnimationNotifyTable();
		if (GlobalStateCount <= 0 || GlobalStateCount > FluxPrimeMaxGlobalStateCount)
		{
			AddError(Result, INDEX_NONE, {}, TEXT("GlobalStateCount"),
				FString::Printf(TEXT("Global state count %d is empty or exceeds the int8 runtime carrier limit of %d."),
					GlobalStateCount, FluxPrimeMaxGlobalStateCount));
			return Result;
		}

		const int32 ArchetypeCount = ResolvedAnimationData.Num();
		if (ArchetypeCount == 0 || ArchetypeCount > MAX_int8 + 1)
		{
			AddError(Result, INDEX_NONE, {}, TEXT("ResolvedAnimationData"),
				TEXT("Expected 1 to 128 animation archetypes for int8 indexing."));
			return Result;
		}

		const int32 SlotCount = static_cast<int32>(int64(ArchetypeCount) * GlobalStateCount);
		TArray<int32> DefinitionIndices;
		DefinitionIndices.Init(INDEX_NONE, SlotCount);
		int64 TotalClips = 0;
		int64 TotalNotifies = 0;
		for (int32 Archetype = 0; Archetype < ArchetypeCount; ++Archetype)
		{
			const UFluxPrimeAnimationData* Data = ResolvedAnimationData[Archetype];
			if (!Data)
			{
				AddError(Result, Archetype, {}, TEXT("AnimationData"), TEXT("no animation asset is resolved."));
				continue;
			}
			ValidateBake(*Data, Archetype, Result);

			for (int32 Index = 0; Index < Data->DataAnimations.Num(); ++Index)
			{
				const auto& Definition = Data->DataAnimations[Index];
				const FGameplayTag Tag = Definition.StateTag;
				const FString Field = FString::Printf(TEXT("DataAnimations[%d]"), Index);
				const int32 State = GetStateID.IsSet() && Tag.IsValid() ? GetStateID(Tag) : INDEX_NONE;
				if (State < 0 || State >= GlobalStateCount)
				{
					AddError(Result, Archetype, Tag, Field + TEXT(".StateTag"),
						TEXT("State is not registered in the global state table."));
					continue;
				}

				int32& Existing = DefinitionIndices[Archetype * GlobalStateCount + State];
				if (Existing != INDEX_NONE)
				{
					AddError(Result, Archetype, Tag, Field + TEXT(".StateTag"),
						FString::Printf(TEXT("Duplicate state slot %d already authored at DataAnimations[%d].StateTag."),
							State, Existing));
					continue;
				}
				Existing = Index;

				const auto Variants = UFluxPrimeAnimationData::GetEffectiveVariants(Definition);
				TotalClips += Variants.Num();
				if (Variants.IsEmpty() || TotalClips > MAX_int32)
				{
					AddError(Result, Archetype, Tag, Field + TEXT(".Variants"),
						TEXT("Expected at least one variant and an int32 flat clip count."));
					return Result;
				}
				for (int32 Ordinal = 0; Ordinal < Variants.Num(); ++Ordinal)
				{
					const auto& Variant = Variants[Ordinal];
					const FString ClipField = Field + FString::Printf(TEXT(".Variants[%d]"), Ordinal);
					if (!FMath::IsFinite(Variant.Weight) || Variant.Weight <= 0.0f)
					{
						AddError(Result, Archetype, Tag, ClipField + TEXT(".Weight"), TEXT("Expected a finite positive weight."));
					}
					if (!Data->Animations.IsValidIndex(Variant.AnimationIndex))
					{
						AddError(Result, Archetype, Tag, ClipField + TEXT(".AnimationIndex"), TEXT("Unknown baked VAT index."));
						continue;
					}
					const auto& Bake = Data->Animations[Variant.AnimationIndex];
					if (Variant.AnimationStartFrame != Bake.StartFrame || Variant.AnimationEndFrame != Bake.EndFrame)
					{
						AddError(Result, Archetype, Tag, ClipField,
							FString::Printf(TEXT("Cached range [%d, %d] differs from baked range [%d, %d]."),
								Variant.AnimationStartFrame, Variant.AnimationEndFrame, Bake.StartFrame, Bake.EndFrame));
					}
					TotalNotifies += Variant.Notifies.Num();
					if (TotalNotifies > MAX_int32)
					{
						AddError(Result, Archetype, Tag, ClipField + TEXT(".Notifies"), TEXT("Flat notify count exceeds int32."));
						return Result;
					}
				}
			}
		}
		if (!Result.Errors.IsEmpty()) return Result;

		FFluxPrimeRuntimeAnimationNotifyTable Table;
		Table.GlobalStateCount = GlobalStateCount;
		Table.StateClipRanges.SetNum(SlotCount);
		Table.StateRanges.SetNum(SlotCount);
		Table.FlatClips.Reserve(static_cast<int32>(TotalClips));
		Table.FlatNotifies.Reserve(static_cast<int32>(TotalNotifies));
		for (int32 Slot = 0; Slot < SlotCount; ++Slot)
		{
			const int32 Index = DefinitionIndices[Slot];
			if (Index == INDEX_NONE) continue;

			const int32 Archetype = Slot / GlobalStateCount;
			const auto& Definition = ResolvedAnimationData[Archetype]->DataAnimations[Index];
			const auto Variants = UFluxPrimeAnimationData::GetEffectiveVariants(Definition);
			auto& Range = Table.StateClipRanges[Slot];
			Range.Start = Table.FlatClips.Num();
			Range.Count = Variants.Num();
			Range.bForceNotify = Definition.AnimationForceNotify;
			Range.bRerollOnLoop = Definition.bRerollOnLoop;
			for (int32 Ordinal = 0; Ordinal < Variants.Num(); ++Ordinal)
			{
				EmitClip(Variants[Ordinal], FString::Printf(TEXT("DataAnimations[%d].Variants[%d]"), Index, Ordinal),
					Archetype, Definition.StateTag, GetNotifyID, Table, Result);
			}
			// Legacy callers have no selected ordinal. Never expose a merged slice.
			if (Range.Count == 1)
			{
				Table.StateRanges[Slot] = Table.FlatClips[Range.Start].NotifyRange;
			}
		}
		if (!Result.Errors.IsEmpty()) return Result;
		if (Table.FlatClips.Num() != TotalClips || Table.FlatNotifies.Num() != TotalNotifies)
		{
			AddError(Result, INDEX_NONE, {}, TEXT("DataAnimations"), TEXT("Compiled clip or notify count changed during compilation."));
			return Result;
		}
		Out = MoveTemp(Table);
		Result.bSuccess = true;
		return Result;
	}
}
