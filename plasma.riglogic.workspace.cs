// #pl-version 1

using PlasmaBuild.Core.Configuration;
using PlasmaBuild.Core.Rules;

public class PlasmaRigLogicWorkspace : WorkspaceRules
{
    public PlasmaRigLogicWorkspace(BuildContext context) : base(context)
    {
        TargetNames.Add("RigLogicPlugin");
        TargetNames.Add("EditorPluginRigLogic");
        TargetNames.Add("RigLogicTest");
    }
}
