using PlasmaBuild.Core.Configuration;
using PlasmaBuild.Core.Rules;

public class EditorPluginRigLogicModule : ModuleRules
{
    public EditorPluginRigLogicModule(BuildContext context) : base(context)
    {
        PlasmaPackageSdk.ConfigurePackageModule(this, context, "Source/EditorPluginRigLogic", "EditorPluginRigLogicPCH.h",
            "BUILDSYSTEM_BUILDING_EDITORPLUGINRIGLOGIC_LIB");

        PlasmaPackageSdk.ConfigureEditorSdkConsumer(this, context);
        PlasmaPackageSdk.AddPackagePluginImport(this, context, "Source/RigLogicPlugin", "plRigLogicPlugin");

        // the rig asset's window is built from engine-drawn editor UI panels
        PlasmaPackageSdk.AddImportLibrary(this, context, "plEditorUi");

        // the rig asset writes the runtime DNA layers with the upstream writer
        PrivateDependencies.Add("OpenRigLogicModule");
    }
}
