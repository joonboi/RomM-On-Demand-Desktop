// Append to the production controller for a non-installing wizard smoke test.
var welcome = Controller.prototype.IntroductionPageCallback;
Controller.prototype.IntroductionPageCallback = function() {
    welcome.call(this);
    gui.clickButton(buttons.NextButton, 100);
};

Controller.prototype.DynamicLicensesCallback = function() {
    var page = gui.pageByObjectName("DynamicLicenses");
    var desktop = gui.findChild(page, "DesktopLicense");
    var notices = gui.findChild(page, "ThirdPartyNotices");
    if (page.complete || desktop.plainText.indexOf("Copyright (c) 2026 joonboi") === -1
        || notices.plainText.indexOf("RomM-Engine.txt") === -1) {
        throw new Error("Licenses must display the license texts and require acceptance.");
    }
    gui.findChild(page, "Accept").checked = true;
    if (!page.complete)
        throw new Error("Accepting the license must enable navigation.");
    gui.clickButton(buttons.NextButton, 100);
};

var location = Controller.prototype.TargetDirectoryPageCallback;
Controller.prototype.TargetDirectoryPageCallback = function() {
    location.call(this);
    console.log("ROMM_WIZARD_LICENSE_GATE_PASSED");
    gui.clickButton(buttons.BackButton, 100);
};

var license = Controller.prototype.DynamicLicensesCallback;
Controller.prototype.DynamicLicensesCallback = function() {
    if (gui.pageByObjectName("DynamicLicenses").complete) {
        installer.setMessageBoxAutomaticAnswer("cancelInstallation", QMessageBox.Yes);
        gui.clickButton(buttons.CancelButton, 100);
    } else {
        license.call(this);
    }
};
