// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class fluxPrimeEditor : ModuleRules
{
	public fluxPrimeEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"DeveloperSettings",
				"fluxPrime"
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Slate",
				"SlateCore",
				"InputCore",
				"UnrealEd",
				"PropertyEditor",
				"EditorWidgets",
				"AssetRegistry",
				"GameplayTags",
				"GameplayTagsEditor",
				"AssetTools",
				"ToolMenus",
				"StatusBar",
				"ContentBrowser",
				"DataValidation",
				"Json",
				"Projects",
				"AnimToTextureEditor",
				"MeshDescription",
				"StaticMeshDescription",
				"MeshUtilities",
				"MeshUtilitiesCommon",
				"MeshReductionInterface",
			}
			);
	}
}
