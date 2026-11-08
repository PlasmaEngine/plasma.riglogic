using System.IO;
using PlasmaBuild.Core.Configuration;
using PlasmaBuild.Core.Rules;

// Epic's OpenRigLogic (DNA reader + RigLogic evaluator), compiled unchanged from the pinned snapshot in this
// directory. See PROVENANCE.md for the upstream revision. The library's symbols stay private to each plugin
// that links it.
public class OpenRigLogicModule : ModuleRules
{
    public OpenRigLogicModule(BuildContext context) : base(context)
    {
        Type = ModuleType.ThirdParty;

        var root = Path.Combine(context.ProjectRoot, "ThirdParty", "OpenRigLogic");
        SourceDirectory = Path.Combine(root, "src");
        PublicIncludePaths.Add(Path.Combine(root, "include"));
        PrivateIncludePaths.Add(Path.Combine(root, "src"));

        ExportsSymbols = false;
        CppStandard = CppStandard.Cpp17;
        OptimizeCode = OptimizationLevel.Shipping;
        WarningLevel = WarningLevel.Level1;
        UseUnityBuild = false;
        PCHUsage = PCHUsage.NoPCHs;

        // The upstream CMake defaults (all rotation orders), plus the SSE evaluators every x64 target supports.
        PublicDefinitions.Add("RL_BUILD_WITH_SSE");
        PublicDefinitions.Add("RL_BUILD_WITH_XYZ_ROTATION_ORDER");
        PublicDefinitions.Add("RL_BUILD_WITH_XZY_ROTATION_ORDER");
        PublicDefinitions.Add("RL_BUILD_WITH_YXZ_ROTATION_ORDER");
        PublicDefinitions.Add("RL_BUILD_WITH_YZX_ROTATION_ORDER");
        PublicDefinitions.Add("RL_BUILD_WITH_ZXY_ROTATION_ORDER");
        PublicDefinitions.Add("RL_BUILD_WITH_ZYX_ROTATION_ORDER");
    }
}
