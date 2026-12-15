function Controller() {
    installer.setValue("LogFileName", "RomM-InstallationLog.txt");
    if (!installer.isInstaller())
        return;

    if (systemInfo.kernelType === "darwin") {
        installer.setValue("RunProgram", "/usr/bin/open");
        installer.installationFinished.connect(this,
            this.signMacMaintenance);
    }

    installer.setValue("RunProgramDescription", "Launch %1");
    installer.setDefaultPageVisible(QInstaller.ComponentSelection, false);
    installer.setDefaultPageVisible(QInstaller.ReadyForInstallation, false);
    installer.setDefaultPageVisible(QInstaller.LicenseCheck, false);
    installer.setDefaultPageVisible(QInstaller.StartMenuSelection, false);
    installer.setMessageBoxAutomaticAnswer("installationErrorWithCancel", QMessageBox.Cancel);
    var target = gui.pageWidgetByObjectName("TargetDirectoryPage");
    if (target)
        target.title = "Install Location";
}

Controller.prototype.IntroductionPageCallback = function() {
    if (!installer.isInstaller()) {
        var page = gui.currentPageWidget();
        page.title = "Maintenance Actions";

        var message = gui.findChild(page, "MessageLabel");
        if (message)
            message.text = "Choose how you would like to maintain RomM-On-Demand Desktop.";

        var parent = page;
        var sidebar = null;

        while (parent && !sidebar) {
            sidebar = gui.findChild(parent, "PageListPixmapLabel");

            if (!sidebar)
                parent = parent.parent;
        }

        console.log("RomM-On-Demand: Maintenance sidebar " +
            (sidebar ? "located" : "not found"));
        if (sidebar) {
            sidebar.text =
                '<img src=":/metadata/installer-config/maintenance_sidebar" width="200" height="210">';
        }
        return;
    }
    var page = gui.currentPageWidget();
    page.title = "Welcome";
    var message = gui.findChild(page, "MessageLabel");
    if (message)
        message.text = "Access games from your RomM server. This wizard installs RomM-On-Demand Desktop.";
};

Controller.prototype.TargetDirectoryPageCallback = function() {
    if (!installer.isInstaller())
        return;
    var page = gui.currentPageWidget();
    page.title = "Install Location";
    var message = gui.findChild(page, "MessageLabel");
    if (message)
        message.text = "Choose the installation folder for RomM-On-Demand Desktop.";
};

Controller.prototype.PerformInstallationPageCallback = function() {
    if (installer.isInstaller())
        gui.currentPageWidget().title = "Installing";
    else if (installer.isUninstaller())
        gui.currentPageWidget().title = "Uninstalling";
    else
        gui.currentPageWidget().title = "Applying Changes";
};

Controller.prototype.FinishedPageCallback = function() {
    if (!installer.isInstaller())
        return;
    var page = gui.currentPageWidget();
    page.title = "Finish";

    if (installer.status === 0) {
        var successMessage = gui.findChild(page, "MessageLabel");
        if (successMessage)
            successMessage.text =
                "RomM-On-Demand Desktop has been installed on your computer.\n\n" +
                "Installation location:";
    }

    var launch = gui.findChild(page, "RunItCheckBox");
    if (systemInfo.kernelType === "linux"
        && installer.fileExists(installer.value("TargetDir") + "/installer/session-restart-required.txt")) {
        if (launch) {
            launch.checked = false;
            launch.visible = false;
        }
        if (!this.loginLaunchOffered) {
            this.loginLaunchOffered = true;
            var answer = QMessageBox.question("rommNextLogin", "Launch after next login",
                "Launch RomM-On-Demand Desktop automatically after your next login? This is a one-time launch.",
                QMessageBox.Yes | QMessageBox.No, QMessageBox.Yes);
            if (answer === QMessageBox.Yes) {
                var target = installer.value("TargetDir");
                var result = installer.execute("/bin/bash", [target + "/installer/user-integration.sh", "schedule-login", target]);
                if (result[1] !== 0)
                    QMessageBox.warning("rommNextLoginFailed", "Automatic launch unavailable", "Please launch RomM-On-Demand Desktop manually after logging in.", QMessageBox.Ok);
            }
        }
        var notice = gui.findChild(page, "FinishText");
        if (notice)
            notice.text = "Log out and back in before launching RomM-On-Demand Desktop. GNOME needs to load its newly installed system tray extension.\n\n" + notice.text;
    }
    if (launch && launch.visible && systemInfo.kernelType === "winnt"
        && installer.fileExists(installer.value("TargetDir") + "/installer/restart-required.txt")) {
        launch.checked = false;
        launch.visible = false;
        var notice = gui.findChild(page, "FinishText");
        if (notice)
            notice.text = "Restart Windows before launching RomM-On-Demand Desktop.\n\n" + notice.text;
    }
    if (launch && launch.visible && systemInfo.kernelType === "darwin") {
        var notice = gui.findChild(page, "FinishText");
        if (notice)
            notice.text = "If macOS blocks macFUSE, allow it in System Settings → Privacy & Security and restart if prompted. On Apple Silicon, if macOS asks you to enable system extensions, restart into macOS Recovery, open Startup Security Utility, and select Reduced Security with user management of kernel extensions enabled. Restart, then approve macFUSE in Privacy & Security.\n\n" + notice.text;
    }
};


Controller.prototype.signMacMaintenance = function() {
    // IFW Success is EXIT_SUCCESS (0).
    if (!installer.isInstaller() || installer.status !== 0)
        return;

    var app = installer.value("TargetDir") + "/RomM-Maintenance.app";

    var metadata = installer.execute("/usr/libexec/PlistBuddy", [
        "-c",
        "Set :CFBundleIdentifier app.romm.ondemand.desktop.maintenance",
        app + "/Contents/Info.plist"
    ]);

    var result = installer.execute("/usr/bin/codesign",
        ["--force", "--sign", "-", app]);

    if (result[1] !== 0 && installer.gainAdminRights()) {
        try {
            result = installer.execute("/usr/bin/codesign",
                ["--force", "--sign", "-", app]);
        } finally {
            installer.dropAdminRights();
        }
    }

    var verify = installer.execute("/usr/bin/codesign",
        ["--verify", "--deep", "--strict", "--all-architectures", app]);

    if (metadata[1] !== 0 || result[1] !== 0 || verify[1] !== 0) {
        QMessageBox.warning("rommMaintenanceSigningFailed",
            "Maintenance tool unavailable",
            "RomM-On-Demand Desktop was installed, but its maintenance tool could not be signed or verified.",
            QMessageBox.Ok);
    }
};

Controller.prototype.ReadyForInstallationPageCallback = function() {
    if (!installer.isUninstaller())
        return;

    var page = gui.currentPageWidget();
    page.title = "Uninstall Summary";

    var message = gui.findChild(page, "RemoveAllMsgLabel");

    if (message && installer.value("RemoveTargetDir") === "false") {
        message.text =
            "RomM-On-Demand Desktop and its installed components will be removed. " +
            "The installation directory and unrelated files will be preserved.";
    }
};
