using UnrealBuildTool;

public class Game1 : ModuleRules
{
	public Game1(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		PublicIncludePaths.Add(ModuleDirectory);
		PublicDependencyModuleNames.AddRange(new[] {
			"Core", "CoreUObject", "Engine", "InputCore", "RHI", "RenderCore", "Slate", "SlateCore", "AudioMixer",
			"ProceduralMeshComponent", "MeshConversion", "MeshDescription", "StaticMeshDescription" });
	}
}
