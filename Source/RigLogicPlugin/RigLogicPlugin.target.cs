using PlasmaBuild.Core.Configuration;
using PlasmaBuild.Core.Rules;

public class RigLogicPluginTarget : TargetRules
{
    public RigLogicPluginTarget(BuildContext context) : base(context)
    {
        Type = TargetType.SharedLibrary;
        OutputName = "plRigLogicPlugin";
        OutputDirectory = PlasmaPackageSdk.PackageBinaryDirectory(context);
        UsePCHFiles = true;
        UseUnityBuild = true;
        UseAdaptiveUnityBuild = true;
        UseIncrementalLinking = true;
        ExtraModules.Add("RigLogicPluginModule");
    }
}
