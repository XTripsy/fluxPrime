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

	struct FLUXPRIME_API FClipAlias
	{
		double Probability = 1.0;
		int32 AliasOrdinal = INDEX_NONE;
	};

	/** SamplerOffset addresses FlatSamplers in the same compilation as the clip ranges. */
	struct FLUXPRIME_API FCompiledAnimationTable
	{
		FFluxPrimeRuntimeAnimationNotifyTable Table;
		TArray<FClipAlias> FlatSamplers;
	};

	// SplitMix64 finalizer. Use fixed-width arithmetic so replay does not depend on engine hash versions.
	inline uint64 MixClipSeed(uint64 Value)
	{
		Value = (Value ^ (Value >> 30)) * 0xbf58476d1ce4e5b9ULL;
		Value = (Value ^ (Value >> 27)) * 0x94d049bb133111ebULL;
		return Value ^ (Value >> 31);
	}

	/** Returns a global FlatClips index. Advance Serial on each entry or requested loop draw. */
	inline int32 SelectClip(const FCompiledAnimationTable& Compiled, uint32 SessionSeed, int32 Archetype,
		uint32 EntitySeed, int32 State, uint32 Serial)
	{
		const auto& Table = Compiled.Table;
		if (Archetype < 0 || Archetype > MAX_int8 || State < 0 || State >= Table.GlobalStateCount
			|| Table.GlobalStateCount > FluxPrimeMaxGlobalStateCount) return INDEX_NONE;
		const int32 Slot = Archetype * Table.GlobalStateCount + State;
		if (!Table.StateClipRanges.IsValidIndex(Slot)) return INDEX_NONE;
		const auto& Range = Table.StateClipRanges[Slot];
		if (Range.Count <= 0 || Range.Start < 0 || Range.Start > Table.FlatClips.Num() - Range.Count) return INDEX_NONE;
		if (Range.Count == 1) return Range.Start;

		// The high half selects a column by multiply-high. Only weighted states need the low half.
		const uint64 Seed = MixClipSeed(((uint64(SessionSeed) << 32) | EntitySeed) + 0x9e3779b97f4a7c15ULL);
		const uint64 Draw = MixClipSeed(Seed ^ (uint64(Archetype) << 48) ^ (uint64(State) << 32) ^ Serial);
		const int32 Column = static_cast<int32>(((Draw >> 32) * uint64(Range.Count)) >> 32);
		if (Range.SamplerOffset == INDEX_NONE) return Range.Start + Column;
		if (Range.SamplerOffset < 0 || Range.SamplerOffset > Compiled.FlatSamplers.Num() - Range.Count) return INDEX_NONE;
		const auto& Entry = Compiled.FlatSamplers[Range.SamplerOffset + Column];
		const double Coin = static_cast<uint32>(Draw) * (1.0 / 4294967296.0);
		const int32 Ordinal = Coin < Entry.Probability ? Column : Entry.AliasOrdinal;
		return Ordinal >= 0 && Ordinal < Range.Count ? Range.Start + Ordinal : INDEX_NONE;
	}

	/** Walker/Vose alias construction for a validated, unequal-weight slice. */
	inline bool BuildSampler(TConstArrayView<FFluxPrimeAnimationVariant> Variants, TArray<FClipAlias>& Entries)
	{
		double Total = 0.0;
		for (const auto& Variant : Variants) Total += Variant.Weight;
		if (!FMath::IsFinite(Total) || Total <= 0.0) return false;

		const int32 Count = Variants.Num();
		const int32 Offset = Entries.AddDefaulted(Count);
		TArray<int32, TInlineAllocator<16>> Small, Large;
		const double Scale = Count / Total;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			auto& Entry = Entries[Offset + Index];
			Entry.Probability = Variants[Index].Weight * Scale;
			Entry.AliasOrdinal = Index;
			(Entry.Probability < 1.0 ? Small : Large).Add(Index);
		}
		while (!Small.IsEmpty() && !Large.IsEmpty())
		{
			const int32 Under = Small.Pop(EAllowShrinking::No);
			const int32 Over = Large.Pop(EAllowShrinking::No);
			auto& Bucket = Entries[Offset + Under];
			Bucket.AliasOrdinal = Over;
			double& Remaining = Entries[Offset + Over].Probability;
			Remaining = (Remaining - 1.0) + Bucket.Probability;
			(Remaining < 1.0 ? Small : Large).Add(Over);
		}
		// Roundoff can leave full columns on either worklist. Their alias is the column itself.
		for (int32 Index = 0; Index < Count; ++Index)
		{
			auto& Entry = Entries[Offset + Index];
			if (!FMath::IsFinite(Entry.Probability) || Entry.Probability <= 0.0
				|| Entry.AliasOrdinal < 0 || Entry.AliasOrdinal >= Count) return false;
			if (Entry.AliasOrdinal == Index) Entry.Probability = 1.0;
			if (Entry.Probability > 1.0) return false;
		}
		return true;
	}

	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		const FGetStateID& GetStateID,
		const FGetNotifyID& GetNotifyID,
		int32 GlobalStateCount,
		FCompiledAnimationTable& Out)
	{
		FFluxPrimeAnimationNotifyCompileResult Result;
		Out = FCompiledAnimationTable();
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
		struct FSlot
		{
			int32 DefinitionIndex = INDEX_NONE;
			bool bWeighted = false;
		};
		TArray<FSlot> Slots;
		Slots.SetNum(SlotCount);
		int64 TotalClips = 0;
		int64 TotalNotifies = 0;
		int64 TotalSamplers = 0;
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

				auto& Pending = Slots[Archetype * GlobalStateCount + State];
				if (Pending.DefinitionIndex != INDEX_NONE)
				{
					AddError(Result, Archetype, Tag, Field + TEXT(".StateTag"),
						FString::Printf(TEXT("Duplicate state slot %d already authored at DataAnimations[%d].StateTag."),
							State, Pending.DefinitionIndex));
					continue;
				}
				Pending.DefinitionIndex = Index;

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
					if (Variant.Weight != Variants[0].Weight) Pending.bWeighted = true;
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
				// A subset of the checked flat clip count, at most one entry per clip.
				if (Pending.bWeighted) TotalSamplers += Variants.Num();
			}
		}
		if (!Result.Errors.IsEmpty()) return Result;

		FCompiledAnimationTable Compiled;
		auto& Table = Compiled.Table;
		Compiled.FlatSamplers.Reserve(static_cast<int32>(TotalSamplers));
		Table.GlobalStateCount = GlobalStateCount;
		Table.StateClipRanges.SetNum(SlotCount);
		Table.StateRanges.SetNum(SlotCount);
		Table.FlatClips.Reserve(static_cast<int32>(TotalClips));
		Table.FlatNotifies.Reserve(static_cast<int32>(TotalNotifies));
		for (int32 Slot = 0; Slot < SlotCount; ++Slot)
		{
			const int32 Index = Slots[Slot].DefinitionIndex;
			if (Index == INDEX_NONE) continue;

			const int32 Archetype = Slot / GlobalStateCount;
			const auto& Definition = ResolvedAnimationData[Archetype]->DataAnimations[Index];
			const auto Variants = UFluxPrimeAnimationData::GetEffectiveVariants(Definition);
			auto& Range = Table.StateClipRanges[Slot];
			Range.Start = Table.FlatClips.Num();
			Range.Count = Variants.Num();
			Range.bForceNotify = Definition.AnimationForceNotify;
			Range.bRerollOnLoop = Definition.bRerollOnLoop;
			if (Slots[Slot].bWeighted)
			{
				Range.SamplerOffset = Compiled.FlatSamplers.Num();
				if (!BuildSampler(Variants, Compiled.FlatSamplers))
				{
					AddError(Result, Archetype, Definition.StateTag, FString::Printf(TEXT("DataAnimations[%d].Variants"), Index),
						TEXT("Could not build a valid weighted clip sampler."));
					return Result;
				}
			}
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
		if (Table.FlatClips.Num() != TotalClips || Table.FlatNotifies.Num() != TotalNotifies
			|| Compiled.FlatSamplers.Num() != TotalSamplers)
		{
			AddError(Result, INDEX_NONE, {}, TEXT("DataAnimations"), TEXT("Compiled clip, notify or sampler count changed during compilation."));
			return Result;
		}
		Out = MoveTemp(Compiled);
		Result.bSuccess = true;
		return Result;
	}

	/** Legacy notify-only callers cannot retain sampler offsets without their backing storage. */
	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		const FGetStateID& GetStateID, const FGetNotifyID& GetNotifyID, int32 GlobalStateCount,
		FFluxPrimeRuntimeAnimationNotifyTable& Out)
	{
		FCompiledAnimationTable Compiled;
		auto Result = Compile(ResolvedAnimationData, GetStateID, GetNotifyID, GlobalStateCount, Compiled);
		Out = MoveTemp(Compiled.Table);
		if (!Compiled.FlatSamplers.IsEmpty())
		{
			for (auto& Range : Out.StateClipRanges) Range.SamplerOffset = INDEX_NONE;
		}
		return Result;
	}
}
