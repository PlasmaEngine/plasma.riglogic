using PlasmaBuild.Core.Configuration;
using PlasmaBuild.Core.Rules;

public class RigLogicPluginModule : ModuleRules
{
    public RigLogicPluginModule(BuildContext context) : base(context)
    {
        PlasmaPackageSdk.ConfigurePackageModule(this, context, "Source/RigLogicPlugin",
            "RigLogicPCH.h", "BUILDSYSTEM_BUILDING_RIGLOGICPLUGIN_LIB");

        // the evaluator is compiled into this DLL; its headers stay out of the plugin's public headers
        PrivateDependencies.Add("OpenRigLogicModule");

        // tangents for meshes built from DNA files
        PrivateDependencies.Add("RigLogicMikkModule");
    }
}
