using PlasmaBuild.Core.Configuration;
using PlasmaBuild.Core.Rules;

public class RigLogicTestModule : ModuleRules
{
    public RigLogicTestModule(BuildContext context) : base(context)
    {
        PlasmaPackageSdk.ConfigurePackageModule(this, context, "Tests/RigLogicTest", "RigLogicTestPCH.h", "BUILDSYSTEM_BUILDING_RIGLOGICTEST_LIB");
        PlasmaPackageSdk.AddPackagePluginImport(this, context, "Source/RigLogicPlugin", "plRigLogicPlugin");

        // the checks read DNA geometry through the upstream API directly
        PrivateDependencies.Add("OpenRigLogicModule");
    }
}
