#pragma once

#include "CoreMinimal.h"
#include "Algo/StableSort.h"
#include "Containers/ArrayView.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"

/** One rejected authored notify (or archetype/state/variant/bake) during compilation. */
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

/**
 * Pure authoring -> runtime compile step.
 *
 * Compiles in (archetype, state) slot order, then authored variant order.
 * Resolves state/notify tags, validates VAT bake budgets (1..65,535 frames),
 * packs 2-tier flat clip and notify slices, and publishes atomically only on success.
 * No world, no datastores, no UObject ownership: safe to unit test.
 */
namespace FluxPrimeAnimationNotifyCompile
{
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
		const FFluxPrimeRuntimeAnimationNotifyTable& Table = Compiled.Table;
		if (Archetype < 0 || Archetype > MAX_int8 || State < 0 || State >= Table.GlobalStateCount
			|| Table.GlobalStateCount > FluxPrimeMaxGlobalStateCount)
		{
			return INDEX_NONE;
		}

		const int32 Slot = Archetype * Table.GlobalStateCount + State;
		if (!Table.StateClipRanges.IsValidIndex(Slot))
		{
			return INDEX_NONE;
		}

		const FFluxPrimeRuntimeStateClipRange& Range = Table.StateClipRanges[Slot];
		if (Range.Count <= 0 || Range.Start < 0 || Range.Start > Table.FlatClips.Num() - Range.Count)
		{
			return INDEX_NONE;
		}
		if (Range.Count == 1)
		{
			return Range.Start;
		}

		// The high half selects a column by multiply-high. Only weighted states need the low half.
		const uint64 Seed = MixClipSeed(((static_cast<uint64>(SessionSeed) << 32) | EntitySeed) + 0x9e3779b97f4a7c15ULL);
		const uint64 Draw = MixClipSeed(Seed ^ (static_cast<uint64>(Archetype) << 48) ^ (static_cast<uint64>(State) << 32) ^ Serial);
		const int32 Column = static_cast<int32>(((Draw >> 32) * static_cast<uint64>(Range.Count)) >> 32);
		if (Range.SamplerOffset == INDEX_NONE)
		{
			return Range.Start + Column;
		}
		if (Range.SamplerOffset < 0 || Range.SamplerOffset > Compiled.FlatSamplers.Num() - Range.Count)
		{
			return INDEX_NONE;
		}

		const FClipAlias& Entry = Compiled.FlatSamplers[Range.SamplerOffset + Column];
		const double Coin = static_cast<uint32>(Draw) * (1.0 / 4294967296.0);
		const int32 Ordinal = Coin < Entry.Probability ? Column : Entry.AliasOrdinal;
		return Ordinal >= 0 && Ordinal < Range.Count ? Range.Start + Ordinal : INDEX_NONE;
	}

	/** Walker/Vose alias construction for a validated, unequal-weight slice. */
	inline bool BuildSampler(TConstArrayView<FFluxPrimeAnimationVariant> Variants, TArray<FClipAlias>& Entries)
	{
		double Total = 0.0;
		for (const FFluxPrimeAnimationVariant& Variant : Variants)
		{
			Total += Variant.Weight;
		}
		if (!FMath::IsFinite(Total) || Total <= 0.0)
		{
			return false;
		}

		const int32 Count = Variants.Num();
		const int32 Offset = Entries.AddDefaulted(Count);
		TArray<int32, TInlineAllocator<16>> Small;
		TArray<int32, TInlineAllocator<16>> Large;
		const double Scale = Count / Total;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FClipAlias& Entry = Entries[Offset + Index];
			Entry.Probability = Variants[Index].Weight * Scale;
			Entry.AliasOrdinal = Index;
			(Entry.Probability < 1.0 ? Small : Large).Add(Index);
		}
		while (!Small.IsEmpty() && !Large.IsEmpty())
		{
			const int32 Under = Small.Pop(EAllowShrinking::No);
			const int32 Over = Large.Pop(EAllowShrinking::No);
			FClipAlias& Bucket = Entries[Offset + Under];
			Bucket.AliasOrdinal = Over;
			double& Remaining = Entries[Offset + Over].Probability;
			Remaining = (Remaining - 1.0) + Bucket.Probability;
			(Remaining < 1.0 ? Small : Large).Add(Over);
		}
		// Roundoff can leave full columns on either worklist. Their alias is the column itself.
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FClipAlias& Entry = Entries[Offset + Index];
			if (!FMath::IsFinite(Entry.Probability) || Entry.Probability <= 0.0
				|| Entry.AliasOrdinal < 0 || Entry.AliasOrdinal >= Count)
			{
				return false;
			}
			if (Entry.AliasOrdinal == Index)
			{
				Entry.Probability = 1.0;
			}
			if (Entry.Probability > 1.0)
			{
				return false;
			}
		}
		return true;
	}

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
			AddError(Result, Archetype, FGameplayTag(), TEXT("SampleRate"),
				TEXT("Expected a finite positive VAT sample rate."));
		}

		if (Data.NumFrames < 1 || Data.NumFrames > MAX_uint16)
		{
			AddError(Result, Archetype, FGameplayTag(), TEXT("NumFrames"),
				FString::Printf(TEXT("Baked VAT frame count %d is outside [1, 65535]."), Data.NumFrames));
		}

		if (Data.Animations.IsEmpty())
		{
			AddError(Result, Archetype, FGameplayTag(), TEXT("Animations"), TEXT("No baked VAT clips."));
		}

		for (int32 Index = 0; Index < Data.Animations.Num(); ++Index)
		{
			const FAnimToTextureAnimInfo& Bake = Data.Animations[Index];
			if (Bake.StartFrame < 0 || Bake.EndFrame < Bake.StartFrame || Bake.EndFrame >= Data.NumFrames)
			{
				AddError(Result, Archetype, FGameplayTag(), FString::Printf(TEXT("Animations[%d]"), Index),
					FString::Printf(TEXT("Invalid baked range [%d, %d] for %d frames."),
						Bake.StartFrame, Bake.EndFrame, Data.NumFrames));
			}
		}
	}

	template<typename TResolveNotifyID>
	inline void EmitClip(const FFluxPrimeAnimationVariant& Variant, const FString& Field,
		int32 Archetype, const FGameplayTag& StateTag,
		bool bHasNotifyResolver, TResolveNotifyID&& ResolveNotifyID,
		FFluxPrimeRuntimeAnimationNotifyTable& Table, FFluxPrimeAnimationNotifyCompileResult& Result)
	{
		FFluxPrimeRuntimeAnimationClip& Clip = Table.FlatClips.AddDefaulted_GetRef();
		Clip.VATIndex = Variant.AnimationIndex;
		Clip.StartFrame = static_cast<uint16>(Variant.AnimationStartFrame);
		Clip.EndFrame = static_cast<uint16>(Variant.AnimationEndFrame);

		FFluxPrimeRuntimeNotifyRange& Range = Clip.NotifyRange;
		Range.Start = Table.FlatNotifies.Num();

		for (int32 Index = 0; Index < Variant.Notifies.Num(); ++Index)
		{
			const FFluxPrimeAnimationNotify& Notify = Variant.Notifies[Index];
			const int32 ID = bHasNotifyResolver && Notify.AnimationNotifyTag.IsValid()
				? ResolveNotifyID(Notify.AnimationNotifyTag)
				: INDEX_NONE;
			if (ID < 0)
			{
				AddError(Result, Archetype, StateTag,
					Field + FString::Printf(TEXT(".Notifies[%d].AnimationNotifyTag"), Index),
					FString::Printf(TEXT("Notify tag '%s' is not registered."), *Notify.AnimationNotifyTag.ToString()));
				continue;
			}

			if (Notify.AnimationNotifyFrame < Clip.StartFrame || Notify.AnimationNotifyFrame > Clip.EndFrame)
			{
				AddError(Result, Archetype, StateTag,
					Field + FString::Printf(TEXT(".Notifies[%d].AnimationNotifyFrame"), Index),
					FString::Printf(TEXT("Notify frame %d is outside clip [%d, %d]."),
						Notify.AnimationNotifyFrame, Clip.StartFrame, Clip.EndFrame));
				continue;
			}

			FFluxPrimeRuntimeAnimationNotify& Runtime = Table.FlatNotifies.AddDefaulted_GetRef();
			Runtime.AnimationNotifyID = ID;
			Runtime.AnimationNotifyFrame = Notify.AnimationNotifyFrame;
		}

		Range.Count = Table.FlatNotifies.Num() - Range.Start;
		if (Range.Count > 1)
		{
			Algo::StableSort(
				MakeArrayView(&Table.FlatNotifies[Range.Start], Range.Count),
				[](const FFluxPrimeRuntimeAnimationNotify& A, const FFluxPrimeRuntimeAnimationNotify& B)
				{
					return A.AnimationNotifyFrame < B.AnimationNotifyFrame;
				});
		}
	}

	namespace Detail
	{
		template<typename TResolveStateID, typename TResolveNotifyID>
		inline FFluxPrimeAnimationNotifyCompileResult CompileImpl(
			const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
			bool bHasStateResolver,
			TResolveStateID&& ResolveStateID,
			bool bHasNotifyResolver,
			TResolveNotifyID&& ResolveNotifyID,
			int32 GlobalStateCount,
			FCompiledAnimationTable& Out)
		{
			FFluxPrimeAnimationNotifyCompileResult Result;
			Out = FCompiledAnimationTable();

			if (GlobalStateCount <= 0)
			{
				AddError(Result, INDEX_NONE, FGameplayTag(), TEXT("GlobalStateCount"),
					TEXT("Animation notify compile failed: global state table is empty."));
				return Result;
			}

			if (GlobalStateCount > FluxPrimeMaxGlobalStateCount)
			{
				AddError(Result, INDEX_NONE, FGameplayTag(), TEXT("GlobalStateCount"),
					FString::Printf(TEXT("Animation notify compile global state count %d exceeds the int8 runtime ")
						TEXT("carrier limit of %d."), GlobalStateCount, FluxPrimeMaxGlobalStateCount));
				return Result;
			}

			const int32 ArchetypeCount = ResolvedAnimationData.Num();
			if (ArchetypeCount == 0 || ArchetypeCount > MAX_int8 + 1)
			{
				AddError(Result, INDEX_NONE, FGameplayTag(), TEXT("ResolvedAnimationData"),
					TEXT("Expected 1 to 128 animation archetypes for int8 indexing."));
				return Result;
			}

			const int32 SlotCount = static_cast<int32>(static_cast<int64>(ArchetypeCount) * GlobalStateCount);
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

			// Pass 1: validate bakes, reject duplicate state slots, and compute checked flat buffer sizes.
			for (int32 Archetype = 0; Archetype < ArchetypeCount; ++Archetype)
			{
				const UFluxPrimeAnimationData* Data = ResolvedAnimationData[Archetype];
				if (!Data)
				{
					AddError(Result, Archetype, FGameplayTag(), TEXT("AnimationData"),
						FString::Printf(TEXT("Animation notify compile archetype %d: no animation asset is resolved."),
							Archetype));
					continue;
				}

				ValidateBake(*Data, Archetype, Result);

				for (int32 Index = 0; Index < Data->DataAnimations.Num(); ++Index)
				{
					const FFluxPrimeAnimationDefinition& Definition = Data->DataAnimations[Index];
					const FGameplayTag Tag = Definition.StateTag;
					const FString Field = FString::Printf(TEXT("DataAnimations[%d]"), Index);

					if (!bHasStateResolver)
					{
						AddError(Result, Archetype, Tag, Field + TEXT(".StateTag"),
							TEXT("Animation notify compile needs a state-id resolver."));
						continue;
					}

					const int32 State = Tag.IsValid() ? ResolveStateID(Tag) : INDEX_NONE;
					if (State < 0 || State >= GlobalStateCount)
					{
						AddError(Result, Archetype, Tag, Field + TEXT(".StateTag"),
							FString::Printf(TEXT("State '%s' is not registered in the global state table (count %d)."),
								*Tag.ToString(), GlobalStateCount));
						continue;
					}

					FSlot& Pending = Slots[Archetype * GlobalStateCount + State];
					if (Pending.DefinitionIndex != INDEX_NONE)
					{
						AddError(Result, Archetype, Tag, Field + TEXT(".StateTag"),
							FString::Printf(TEXT("Duplicate state slot %d already authored at DataAnimations[%d].StateTag."),
								State, Pending.DefinitionIndex));
						continue;
					}
					Pending.DefinitionIndex = Index;

					const TConstArrayView<FFluxPrimeAnimationVariant> Variants =
						UFluxPrimeAnimationData::GetEffectiveVariants(Definition);
					TotalClips += Variants.Num();
					if (Variants.IsEmpty() || TotalClips > MAX_int32)
					{
						AddError(Result, Archetype, Tag, Field + TEXT(".Variants"),
							TEXT("Expected at least one variant and an int32 flat clip count."));
						return Result;
					}

					for (int32 Ordinal = 0; Ordinal < Variants.Num(); ++Ordinal)
					{
						const FFluxPrimeAnimationVariant& Variant = Variants[Ordinal];
						if (Variant.Weight != Variants[0].Weight)
						{
							Pending.bWeighted = true;
						}
						const FString ClipField = Field + FString::Printf(TEXT(".Variants[%d]"), Ordinal);

						if (!FMath::IsFinite(Variant.Weight) || Variant.Weight <= 0.0f)
						{
							AddError(Result, Archetype, Tag, ClipField + TEXT(".Weight"),
								TEXT("Expected a finite positive weight."));
						}

						if (!Data->Animations.IsValidIndex(Variant.AnimationIndex))
						{
							AddError(Result, Archetype, Tag, ClipField + TEXT(".AnimationIndex"),
								TEXT("Unknown baked VAT index."));
							continue;
						}

						const FAnimToTextureAnimInfo& Bake = Data->Animations[Variant.AnimationIndex];
						if (Variant.AnimationStartFrame != Bake.StartFrame || Variant.AnimationEndFrame != Bake.EndFrame)
						{
							AddError(Result, Archetype, Tag, ClipField,
								FString::Printf(TEXT("Cached range [%d, %d] differs from baked range [%d, %d]."),
									Variant.AnimationStartFrame, Variant.AnimationEndFrame, Bake.StartFrame, Bake.EndFrame));
						}

						TotalNotifies += Variant.Notifies.Num();
						if (TotalNotifies > MAX_int32)
						{
							AddError(Result, Archetype, Tag, ClipField + TEXT(".Notifies"),
								TEXT("Flat notify count exceeds int32."));
							return Result;
						}
					}

					// A subset of the checked flat clip count: at most one alias entry per clip.
					if (Pending.bWeighted)
					{
						TotalSamplers += Variants.Num();
					}
				}
			}

			if (!Result.Errors.IsEmpty())
			{
				return Result;
			}

			// Pass 2: build 2-tier flat slices and alias tables in slot order, publishing atomically.
			FCompiledAnimationTable Compiled;
			FFluxPrimeRuntimeAnimationNotifyTable& Table = Compiled.Table;
			Compiled.FlatSamplers.Reserve(static_cast<int32>(TotalSamplers));
			Table.GlobalStateCount = GlobalStateCount;
			Table.StateClipRanges.SetNum(SlotCount);
			Table.StateRanges.SetNum(SlotCount);
			Table.FlatClips.Reserve(static_cast<int32>(TotalClips));
			Table.FlatNotifies.Reserve(static_cast<int32>(TotalNotifies));

			for (int32 Slot = 0; Slot < SlotCount; ++Slot)
			{
				const int32 Index = Slots[Slot].DefinitionIndex;
				if (Index == INDEX_NONE)
				{
					continue;
				}

				const int32 Archetype = Slot / GlobalStateCount;
				const FFluxPrimeAnimationDefinition& Definition = ResolvedAnimationData[Archetype]->DataAnimations[Index];
				const TConstArrayView<FFluxPrimeAnimationVariant> Variants =
					UFluxPrimeAnimationData::GetEffectiveVariants(Definition);

				FFluxPrimeRuntimeStateClipRange& Range = Table.StateClipRanges[Slot];
				Range.Start = Table.FlatClips.Num();
				Range.Count = Variants.Num();
				Range.bForceNotify = Definition.AnimationForceNotify;
				Range.bRerollOnLoop = Definition.bRerollOnLoop;

				if (Slots[Slot].bWeighted)
				{
					Range.SamplerOffset = Compiled.FlatSamplers.Num();
					if (!BuildSampler(Variants, Compiled.FlatSamplers))
					{
						AddError(Result, Archetype, Definition.StateTag,
							FString::Printf(TEXT("DataAnimations[%d].Variants"), Index),
							TEXT("Could not build a valid weighted clip sampler."));
						return Result;
					}
				}

				for (int32 Ordinal = 0; Ordinal < Variants.Num(); ++Ordinal)
				{
					EmitClip(
						Variants[Ordinal],
						FString::Printf(TEXT("DataAnimations[%d].Variants[%d]"), Index, Ordinal),
						Archetype,
						Definition.StateTag,
						bHasNotifyResolver,
						ResolveNotifyID,
						Table,
						Result);
				}

				// Legacy callers have no selected clip ordinal: expose StateRanges only for single-clip slots.
				if (Range.Count == 1)
				{
					Table.StateRanges[Slot] = Table.FlatClips[Range.Start].NotifyRange;
				}
			}

			if (!Result.Errors.IsEmpty())
			{
				return Result;
			}

			if (Table.FlatClips.Num() != TotalClips || Table.FlatNotifies.Num() != TotalNotifies
				|| Compiled.FlatSamplers.Num() != TotalSamplers)
			{
				AddError(Result, INDEX_NONE, FGameplayTag(), TEXT("DataAnimations"),
					TEXT("Compiled clip, notify, or sampler count changed during compilation."));
				return Result;
			}

			Out = MoveTemp(Compiled);
			Result.bSuccess = true;
			return Result;
		}
	}

	/** Primary table-based compile step using borrowed tag views (zero TFunction captures). */
	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		TConstArrayView<FGameplayTag> GlobalStateTags,
		TConstArrayView<FGameplayTag> GlobalNotifyTags,
		FCompiledAnimationTable& Out)
	{
		return Detail::CompileImpl(
			ResolvedAnimationData,
			true,
			[GlobalStateTags](FGameplayTag Tag) -> int32
			{
				return FFluxPrimeGlobalStateTable::FindStateID(GlobalStateTags, Tag);
			},
			true,
			[GlobalNotifyTags](FGameplayTag Tag) -> int32
			{
				return FFluxPrimeGlobalNotifyTable::FindNotifyID(GlobalNotifyTags, Tag);
			},
			GlobalStateTags.Num(),
			Out);
	}

	/** Convenience overload accepting a state tag view and FFluxPrimeGlobalNotifyTable. */
	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		TConstArrayView<FGameplayTag> GlobalStateTags,
		const FFluxPrimeGlobalNotifyTable& GlobalNotifyTable,
		FCompiledAnimationTable& Out)
	{
		return Compile(ResolvedAnimationData, GlobalStateTags, GlobalNotifyTable.View(), Out);
	}

	/** Convenience overload accepting FFluxPrimeGlobalStateTable and FFluxPrimeGlobalNotifyTable directly. */
	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		const FFluxPrimeGlobalStateTable& GlobalStateTable,
		const FFluxPrimeGlobalNotifyTable& GlobalNotifyTable,
		FCompiledAnimationTable& Out)
	{
		return Compile(ResolvedAnimationData, GlobalStateTable.View(), GlobalNotifyTable.View(), Out);
	}

	/** Legacy resolver-based compile overload retained for backwards compatibility with unmigrated callers. */
	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		const FGetStateID& GetStateID,
		const FGetNotifyID& GetNotifyID,
		int32 GlobalStateCount,
		FCompiledAnimationTable& Out)
	{
		return Detail::CompileImpl(
			ResolvedAnimationData,
			GetStateID.IsSet(),
			[&GetStateID](FGameplayTag Tag) -> int32
			{
				return GetStateID(Tag);
			},
			GetNotifyID.IsSet(),
			[&GetNotifyID](FGameplayTag Tag) -> int32
			{
				return GetNotifyID(Tag);
			},
			GlobalStateCount,
			Out);
	}

	/** Table-only adapter over borrowed tag views (zero TFunction captures). */
	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		TConstArrayView<FGameplayTag> GlobalStateTags,
		TConstArrayView<FGameplayTag> GlobalNotifyTags,
		FFluxPrimeRuntimeAnimationNotifyTable& Out)
	{
		FCompiledAnimationTable Compiled;
		FFluxPrimeAnimationNotifyCompileResult Result = Compile(
			ResolvedAnimationData, GlobalStateTags, GlobalNotifyTags, Compiled);
		Out = MoveTemp(Compiled.Table);
		if (!Compiled.FlatSamplers.IsEmpty())
		{
			for (FFluxPrimeRuntimeStateClipRange& Range : Out.StateClipRanges)
			{
				Range.SamplerOffset = INDEX_NONE;
			}
		}
		return Result;
	}

	/** Table-only adapter accepting a state tag view and FFluxPrimeGlobalNotifyTable. */
	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		TConstArrayView<FGameplayTag> GlobalStateTags,
		const FFluxPrimeGlobalNotifyTable& GlobalNotifyTable,
		FFluxPrimeRuntimeAnimationNotifyTable& Out)
	{
		return Compile(ResolvedAnimationData, GlobalStateTags, GlobalNotifyTable.View(), Out);
	}

	/** Table-only adapter accepting FFluxPrimeGlobalStateTable and FFluxPrimeGlobalNotifyTable directly. */
	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		const FFluxPrimeGlobalStateTable& GlobalStateTable,
		const FFluxPrimeGlobalNotifyTable& GlobalNotifyTable,
		FFluxPrimeRuntimeAnimationNotifyTable& Out)
	{
		return Compile(ResolvedAnimationData, GlobalStateTable.View(), GlobalNotifyTable.View(), Out);
	}

	/** Table-only adapter over legacy resolver delegates. */
	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		const FGetStateID& GetStateID,
		const FGetNotifyID& GetNotifyID,
		int32 GlobalStateCount,
		FFluxPrimeRuntimeAnimationNotifyTable& Out)
	{
		FCompiledAnimationTable Compiled;
		FFluxPrimeAnimationNotifyCompileResult Result = Compile(
			ResolvedAnimationData, GetStateID, GetNotifyID, GlobalStateCount, Compiled);
		Out = MoveTemp(Compiled.Table);
		if (!Compiled.FlatSamplers.IsEmpty())
		{
			for (FFluxPrimeRuntimeStateClipRange& Range : Out.StateClipRanges)
			{
				Range.SamplerOffset = INDEX_NONE;
			}
		}
		return Result;
	}
}
