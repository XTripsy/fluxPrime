// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class fluxPrime : ModuleRules
{
	public fluxPrime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicIncludePaths.AddRange(
			new string[] {
				// ... add public include paths required here ...
			}
			);
				
		
		PrivateIncludePaths.AddRange(
			new string[] {
				// ... add other private include paths required here ...
			}
			);
			
		
		// Keep this list limited to modules whose types appear in Public/ headers:
		// GameplayTagContainer.h, NavigationSystem.h, NavMesh/RecastNavMesh.h,
		// AnimToTextureDataAsset.h, StructUtils/InstancedStruct.h, Niagara headers,
		// Engine/DataAsset.h, SoftObjectPath.h, and FUniqueNetIdRepl (defined in
		// Engine, implemented by CoreOnline).
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"GameplayTags",
				"NavigationSystem",
				"Navmesh",
				"AnimToTexture",
				"StructUtils", 
				"Niagara",
				"CoreOnline"
			}
			);

		// Compile-gate high-frequency per-entity inner-loop CPU trace scopes off by default.
		// Propagates to downstream modules (e.g. fluxPrimeCrowds) via public dependency on fluxPrime.
		// Target.GlobalDefinitions may override with FLUXPRIME_VERBOSE_TRACE=1 for deep profiling.
		bool bHasVerboseTraceOverride = false;
		foreach (string Definition in Target.GlobalDefinitions)
		{
			if (Definition == "FLUXPRIME_VERBOSE_TRACE" || Definition.StartsWith("FLUXPRIME_VERBOSE_TRACE="))
			{
				bHasVerboseTraceOverride = true;
				break;
			}
		}
		if (!bHasVerboseTraceOverride)
		{
			PublicDefinitions.Add("FLUXPRIME_VERBOSE_TRACE=0");
		}
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
			}
			);
		
		
		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				// ... add any modules that your module loads dynamically here ...
			}
			);
	}
}
