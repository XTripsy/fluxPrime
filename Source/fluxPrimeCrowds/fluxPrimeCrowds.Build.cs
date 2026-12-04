// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class fluxPrimeCrowds : ModuleRules
{
	public fluxPrimeCrowds(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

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
				"CoreOnline",
				"fluxPrime"
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
			}
			);
	}
}
