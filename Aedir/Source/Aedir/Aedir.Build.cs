using System.IO;
using UnrealBuildTool;

public class Aedir : ModuleRules
{
	public Aedir(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicIncludePaths.Add(ModuleDirectory);

		// The wind plugin's public header reaches into its own internal folder.
		PrivateIncludePaths.Add(Path.Combine(EngineDirectory, "Plugins", "Experimental", "DynamicWind", "Source", "DynamicWind", "Internal"));

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AnimationCore",
			"InputCore",
			"EnhancedInput",
			"PhysicsCore",
			"PhysicsControl",
			"Niagara",
			"DynamicWind",
			"Landscape",
			"ProceduralMeshComponent",
			"NavigationSystem",
			"HairStrandsCore",
			"DeveloperSettings",
			"NetCore",
			"Slate",
			"SlateCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Sockets",
			"Chaos",
			"ClothingSystemRuntimeCommon",
			"ClothingSystemRuntimeInterface",
			"ChaosCloth",
			"CoreOnline",
			"RenderCore",
			"RHI"
		});

		// The morph tools (Dev/AedirMorphTools) write morph targets and moved vertices (normals recomputed) through the
		// skeletal mesh's description, an editor-only path.
		PrivateDependencyModuleNames.AddRange(new string[] { "MeshDescription", "SkeletalMeshDescription", "StaticMeshDescription" });

		// NVIDIA frame generation tells which multiples the card can draw; its plugin is only there on Windows.
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PrivateDependencyModuleNames.Add("StreamlineDLSSGBlueprint");
			PublicDefinitions.Add("AEDIR_WITH_DLSSG=1");
		}
		else
		{
			PublicDefinitions.Add("AEDIR_WITH_DLSSG=0");
		}
	}
}
