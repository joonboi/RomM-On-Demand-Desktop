function Component() {
    installer.setValue("LogFileName", "RomM-InstallationLog.txt");
    if (typeof engineHelper !== "undefined") {
        component.addStopProcessForUpdateRequest(systemInfo.kernelType === "winnt" ?
            "romm-on-demand-desktop.exe" : "romm-on-demand-desktop");
    }
    component.loaded.connect(this, this.addLicenses);
}

Component.prototype.addLicenses = function() {
    if (!installer.isInstaller() || installer.isCommandLineInstance())
        return;
    if (!installer.addWizardPage(component, "Licenses", QInstaller.TargetDirectory))
        throw new Error("Unable to display the required license page.");
    var page = gui.pageByObjectName("DynamicLicenses");
    gui.findChild(page, "DesktopLicense").plainText = desktopLicense;
    gui.findChild(page, "ThirdPartyNotices").plainText = thirdPartyNotices;
    page.complete = false;
    gui.findChild(page, "Accept").toggled.connect(function(accepted) {
        page.complete = accepted;
    });
};

Component.prototype.createOperations = function() {
    component.createOperations();
    if (systemInfo.kernelType === "linux") {
        component.addOperation("Execute", ["/bin/bash", "-c", "@LinuxDependencyCheck@",
            "romm-runtime-dependencies", "@LinuxFuseMinimum@", "@TargetDir@"]);
        component.addOperation("Execute", ["/bin/bash", "@TargetDir@/installer/user-integration.sh",
            "install", "@TargetDir@", "UNDOEXECUTE", "/bin/bash",
            "@TargetDir@/installer/user-integration.sh", "remove", "@TargetDir@"]);
    } else if (systemInfo.kernelType === "winnt") {
        component.addOperation("Execute", ["{0,3010}",
            "powershell.exe", "-NoLogo", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
            "-File", "@TargetDir@/installer/runtime-dependencies.ps1", winFspMinimum,
            "UNDOEXECUTE", "powershell.exe", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
            "-File", "@TargetDir@/installer/runtime-dependencies.ps1", winFspMinimum, "-Cleanup"]);
        component.addOperation("Mkdir", "@UserStartMenuProgramsPath@/RomM-On-Demand Desktop");
        component.addOperation("CreateShortcut", "@TargetDir@/romm-on-demand-desktop.exe",
            "@UserStartMenuProgramsPath@/RomM-On-Demand Desktop/RomM-On-Demand Desktop.lnk", "iconPath=@TargetDir@/romm-on-demand-desktop.ico");
        component.addOperation("CreateShortcut", "@TargetDir@/RomM-Maintenance.exe",
            "@UserStartMenuProgramsPath@/RomM-On-Demand Desktop/RomM-On-Demand Desktop Maintenance.lnk");
    } else if (systemInfo.kernelType === "darwin") {
        var receipt = installer.execute("/usr/sbin/pkgutil", ["--pkg-info", "io.macfuse.installer.components.core"]);
        var installed = receipt[0] && receipt[0].match(/^version: ([0-9]+[.][0-9]+[.][0-9]+)/m);
        if (!installed || !installer.versionMatches(installed[1], ">=" + macFuseMinimum)) {
            component.addElevatedOperation("Execute", ["/usr/sbin/installer",
                "-pkg", "@TargetDir@/RomM-Installer/macfuse.pkg", "-target", "/"]);
        }
    }
    if (typeof engineHelper !== "undefined") {
        var helper = "@TargetDir@/" + engineHelper;
        var arguments = [helper, "--installer-engine", "@TargetDir@/" + engineBaseline];
        if (systemInfo.kernelType !== "darwin")
            arguments.push("UNDOEXECUTE", helper, "--remove-installer-engine");
        component.addOperation("Execute", arguments);
    }
};
