using PlasmaBuild.Core.Configuration;
using PlasmaBuild.Core.Rules;

/// Headless checks for the DNA reader, the rig evaluator and its instances. A console program without a window:
/// run it with the SDK's Binaries/<platform>_<config> directory on PATH.
public class RigLogicTestTarget : TargetRules
{
    public RigLogicTestTarget(BuildContext context) : base(context)
    {
        Type = TargetType.Executable;
        OutputName = "RigLogicTest";
        OutputDirectory = PlasmaPackageSdk.PackageBinaryDirectory(context);
        UsePCHFiles = false;
        UseUnityBuild = false;
        TargetDependencies.Add("RigLogicPlugin");
        ExtraModules.Add("RigLogicTestModule");
    }
}
