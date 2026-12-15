#include "MacOSStartupIntegration.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QXmlStreamWriter>
#include <stdexcept>

namespace desktop {
namespace {
QString label()
{
#if ROMM_DESKTOP_PRODUCTION
    return "app.romm.ondemand.desktop";
#else
    return "app.romm.ondemand.desktop.development";
#endif
}
QString path()
{
    return QDir::home().filePath("Library/LaunchAgents/" + label() + ".plist");
}
}
bool MacOSStartupIntegration::isEnabled() const
{
    return QFile::exists(path());
}
void MacOSStartupIntegration::setEnabled(bool enabled)
{
    if (!enabled) {
        if (QFile::exists(path()) && !QFile::remove(path()))
            throw std::runtime_error("Unable to remove login entry");
        return;
    }
    if (!QDir().mkpath(QDir::home().filePath("Library/LaunchAgents")))
        throw std::runtime_error("Unable to create LaunchAgents directory");
    QSaveFile file(path());
    if (!file.open(QIODevice::WriteOnly))
        throw std::runtime_error("Unable to create login entry");
    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);
    xml.writeStartDocument();
    xml.writeDTD("<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">");
    xml.writeStartElement("plist");
    xml.writeAttribute("version", "1.0");
    xml.writeStartElement("dict");
    xml.writeTextElement("key", "Label");
    xml.writeTextElement("string", label());
    xml.writeTextElement("key", "ProgramArguments");
    xml.writeStartElement("array");
    xml.writeTextElement("string", QCoreApplication::applicationFilePath());
    xml.writeEndElement();
    xml.writeTextElement("key", "RunAtLoad");
    xml.writeEmptyElement("true");
    xml.writeTextElement("key", "LimitLoadToSessionType");
    xml.writeTextElement("string", "Aqua");
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError() || !file.commit())
        throw std::runtime_error("Unable to save login entry");
}
}
