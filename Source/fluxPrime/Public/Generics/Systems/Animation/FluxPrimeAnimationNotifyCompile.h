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

/**
 * Pure authoring -> runtime compile step.
 *
 * Resolves authored notify tags to runtime ids, packs every (archetype, state)
 * slice into one contiguous flat buffer, and sorts each slice by frame.
 * No world, no datastores, no UObject ownership: safe to unit test.
 */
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
			FFluxPrimeRuntimeAnimationNotifyTable& Out)
		{
			FFluxPrimeAnimationNotifyCompileResult Result;
			Out = FFluxPrimeRuntimeAnimationNotifyTable();

			if (GlobalStateCount <= 0)
			{
				AddError(Result, INDEX_NONE, FGameplayTag(), TEXT("GlobalStateCount"),
					TEXT("Animation notify compile needs a non-empty global state table."));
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
			Out.GlobalStateCount = GlobalStateCount;
			Out.StateRanges.SetNumZeroed(ArchetypeCount * GlobalStateCount);
			Out.FlatNotifies.Reset();

			struct FSelectedDefinition
			{
				const FFluxPrimeAnimationDefinition* Definition = nullptr;
				int32 DefinitionIndex = INDEX_NONE;
			};

			TArray<FSelectedDefinition> Selected;
			Selected.SetNum(ArchetypeCount * GlobalStateCount);

			// Pass 1: resolve one definition per (archetype, state). Last duplicate wins.
			for (int32 Archetype = 0; Archetype < ArchetypeCount; ++Archetype)
			{
				const UFluxPrimeAnimationData* AnimationData = ResolvedAnimationData[Archetype];
				if (!AnimationData)
				{
					AddError(Result, Archetype, FGameplayTag(), TEXT("AnimationData"),
						FString::Printf(TEXT("Animation notify compile archetype %d has no resolved animation asset."),
							Archetype));
					continue;
				}

				for (int32 DefinitionIndex = 0; DefinitionIndex < AnimationData->DataAnimations.Num(); ++DefinitionIndex)
				{
					const FFluxPrimeAnimationDefinition& Definition = AnimationData->DataAnimations[DefinitionIndex];
					const FString Field = FString::Printf(TEXT("DataAnimations[%d]"), DefinitionIndex);

					if (!bHasStateResolver)
					{
						AddError(Result, Archetype, Definition.StateTag, Field,
							TEXT("Animation notify compile needs a state-id resolver."));
						continue;
					}

					const int32 StateID = ResolveStateID(Definition.StateTag);
					if (StateID == INDEX_NONE || StateID < 0 || StateID >= GlobalStateCount)
					{
						AddError(Result, Archetype, Definition.StateTag, Field,
							FString::Printf(TEXT("Animation notify compile archetype %d: state tag '%s' is not ")
								TEXT("registered in the global state table (count %d)."),
								Archetype, *Definition.StateTag.ToString(), GlobalStateCount));
						continue;
					}

					if (Definition.AnimationStartFrame < 0 ||
						Definition.AnimationEndFrame < Definition.AnimationStartFrame)
					{
						AddError(Result, Archetype, Definition.StateTag, Field,
							FString::Printf(TEXT("Animation notify compile archetype %d: state '%s' has invalid ")
								TEXT("frames %d-%d."), Archetype, *Definition.StateTag.ToString(),
								Definition.AnimationStartFrame, Definition.AnimationEndFrame));
						continue;
					}

					FSelectedDefinition& Slot = Selected[Archetype * GlobalStateCount + StateID];
					Slot.Definition = &Definition;
					Slot.DefinitionIndex = DefinitionIndex;
				}
			}

			// Pass 2: validate notifies and count the flat buffer size.
			int32 TotalNotifies = 0;
			for (int32 SlotIndex = 0; SlotIndex < Selected.Num(); ++SlotIndex)
			{
				const FSelectedDefinition& Slot = Selected[SlotIndex];
				if (!Slot.Definition) continue;

				const int32 Archetype = SlotIndex / GlobalStateCount;
				FFluxPrimeRuntimeNotifyRange& Range = Out.StateRanges[SlotIndex];
				Range.Start = 0;
				Range.Count = 0;

				for (int32 NotifyIndex = 0; NotifyIndex < Slot.Definition->Notifies.Num(); ++NotifyIndex)
				{
					const FFluxPrimeAnimationNotify& Notify = Slot.Definition->Notifies[NotifyIndex];
					if (!Notify.AnimationNotifyTag.IsValid()) continue;

					const FString Field = FString::Printf(TEXT("DataAnimations[%d].Notifies[%d]"),
						Slot.DefinitionIndex, NotifyIndex);

					if (!bHasNotifyResolver)
					{
						AddError(Result, Archetype, Slot.Definition->StateTag, Field,
							TEXT("Animation notify compile needs a notify-id resolver."));
						continue;
					}

					if (ResolveNotifyID(Notify.AnimationNotifyTag) == INDEX_NONE)
					{
						AddError(Result, Archetype, Slot.Definition->StateTag, Field,
							FString::Printf(TEXT("Animation notify compile: notify tag '%s' is not registered."),
								*Notify.AnimationNotifyTag.ToString()));
						continue;
					}

					if (Notify.AnimationNotifyFrame < Slot.Definition->AnimationStartFrame ||
						Notify.AnimationNotifyFrame > Slot.Definition->AnimationEndFrame)
					{
						AddError(Result, Archetype, Slot.Definition->StateTag, Field,
							FString::Printf(TEXT("Animation notify compile: notify '%s' frame %d is outside clip %d-%d."),
								*Notify.AnimationNotifyTag.ToString(), Notify.AnimationNotifyFrame,
								Slot.Definition->AnimationStartFrame, Slot.Definition->AnimationEndFrame));
						continue;
					}

					++Range.Count;
					++TotalNotifies;
				}
			}

			// Pass 3: fill the flat buffer and sort each slice by frame.
			Out.FlatNotifies.SetNum(TotalNotifies);
			int32 Cursor = 0;

			for (int32 SlotIndex = 0; SlotIndex < Selected.Num(); ++SlotIndex)
			{
				const FSelectedDefinition& Slot = Selected[SlotIndex];
				FFluxPrimeRuntimeNotifyRange& Range = Out.StateRanges[SlotIndex];
				Range.Start = Cursor;

				if (Slot.Definition && bHasNotifyResolver)
				{
					for (const FFluxPrimeAnimationNotify& Notify : Slot.Definition->Notifies)
					{
						if (!Notify.AnimationNotifyTag.IsValid()) continue;

						const int32 NotifyID = ResolveNotifyID(Notify.AnimationNotifyTag);
						if (NotifyID == INDEX_NONE) continue;
						if (Notify.AnimationNotifyFrame < Slot.Definition->AnimationStartFrame ||
							Notify.AnimationNotifyFrame > Slot.Definition->AnimationEndFrame) continue;

						FFluxPrimeRuntimeAnimationNotify& RuntimeNotify = Out.FlatNotifies[Cursor++];
						RuntimeNotify.AnimationNotifyID = NotifyID;
						RuntimeNotify.AnimationNotifyFrame = Notify.AnimationNotifyFrame;
					}
				}

				Range.Count = Cursor - Range.Start;

				if (Range.Count > 1)
				{
					Algo::StableSort(
						MakeArrayView(&Out.FlatNotifies[Range.Start], Range.Count),
						[](const FFluxPrimeRuntimeAnimationNotify& A, const FFluxPrimeRuntimeAnimationNotify& B)
						{
							return A.AnimationNotifyFrame < B.AnimationNotifyFrame;
						});
				}
			}

			check(Cursor == TotalNotifies);
			Result.bSuccess = Result.Errors.IsEmpty();
			return Result;
		}
	}

	/** Pure table-based compile step using borrowed tag views (zero TFunction captures). */
	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		TConstArrayView<FGameplayTag> GlobalStateTags,
		TConstArrayView<FGameplayTag> GlobalNotifyTags,
		FFluxPrimeRuntimeAnimationNotifyTable& Out)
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
		FFluxPrimeRuntimeAnimationNotifyTable& Out)
	{
		return Compile(ResolvedAnimationData, GlobalStateTags, GlobalNotifyTable.View(), Out);
	}

	/** Convenience overload accepting FFluxPrimeGlobalStateTable and FFluxPrimeGlobalNotifyTable directly. */
	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		const FFluxPrimeGlobalStateTable& GlobalStateTable,
		const FFluxPrimeGlobalNotifyTable& GlobalNotifyTable,
		FFluxPrimeRuntimeAnimationNotifyTable& Out)
	{
		return Compile(ResolvedAnimationData, GlobalStateTable.View(), GlobalNotifyTable.View(), Out);
	}

	/** Legacy resolver-based compile overload retained for backwards compatibility with unmigrated callers. */
	inline FFluxPrimeAnimationNotifyCompileResult Compile(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& ResolvedAnimationData,
		const FGetStateID& GetStateID,
		const FGetNotifyID& GetNotifyID,
		int32 GlobalStateCount,
		FFluxPrimeRuntimeAnimationNotifyTable& Out)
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
}
