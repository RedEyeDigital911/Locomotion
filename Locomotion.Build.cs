// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class Locomotion : ModuleRules
{
	public Locomotion(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"UMG",
			"Slate",
			"PhysicsCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[] { });

		PublicIncludePaths.AddRange(new string[] {
			"Locomotion",
			"Locomotion/Variant_Combat",
			"Locomotion/Variant_Combat/AI",
			"Locomotion/Variant_Combat/Animation",
			"Locomotion/Variant_Combat/Gameplay",
			"Locomotion/Variant_Combat/Interfaces",
			"Locomotion/Variant_Combat/UI",
		});

		// Uncomment if you are using Slate UI
		 PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		 PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
