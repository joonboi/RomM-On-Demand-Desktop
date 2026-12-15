#include "SettingsDialog.hpp"

#include "../engine/EngineClient.hpp"
#include "../application/CachePolicy.hpp"
#include <QPalette>
#include <QColor>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QTabWidget>
#include <QVBoxLayout>

#include <stdexcept>

namespace desktop {

SettingsDialog::SettingsDialog(
    EngineClient& engine,
    const LoginDetails& preferences,
    bool connected,
    bool savedConnection,
    QWidget* parent)
    : QDialog(parent),
      engine_(engine),
      originalPreferences_(preferences),
      connected_(connected)
{
    setWindowTitle("Settings");
    resize(640, 580);

    loadEngineSettings();

    auto* layout = new QVBoxLayout(this);
    auto* tabs = new QTabWidget;

    layout->addWidget(tabs);

    auto makeTab = [&](const QString& name) {
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);

        auto* page = new QWidget;
        auto* form = new QFormLayout(page);

        form->setFieldGrowthPolicy(
            QFormLayout::AllNonFixedFieldsGrow);

        scroll->setWidget(page);
        tabs->addTab(scroll, name);

        return form;
    };

    // Connection

    auto* connection = makeTab("Connection");

    auto* server = new QLabel(
        preferences.server.isEmpty()
            ? "Not available"
            : preferences.server);

    auto* username = new QLabel(
        preferences.username.isEmpty()
            ? "Not available"
            : preferences.username);

    server->setTextFormat(Qt::PlainText);
    username->setTextFormat(Qt::PlainText);

    connection->addRow("Server:", server);
    connection->addRow("Username:", username);

    connection->addRow(
        "Status:",
        new QLabel(connected_
            ? "Connected"
            : "Disconnected"));

    connection->addRow(
        "Credentials:",
        new QLabel(savedConnection
            ? "Saved by engine"
            : "Not saved"));

    auto* credentials = new QPushButton(
        "Configure Connection...");

    credentials->setEnabled(!connected_);

    connection->addRow(credentials);

    connect(
        credentials, &QPushButton::clicked,
        this, [this] {
            changeCredentials_ = true;
            reject();
        });

    // General

    auto* general = makeTab("General");

    library_ = new QLineEdit(
        preferences.libraryLocation);

    auto* browse = new QPushButton("Browse...");
    auto* libraryRow = new QHBoxLayout;

    libraryRow->addWidget(library_);
    libraryRow->addWidget(browse);

    library_->setEnabled(!connected_);
    browse->setEnabled(!connected_);

    connect(
        browse, &QPushButton::clicked,
        this, [this] {
            const auto location =
                QFileDialog::getExistingDirectory(
                    this,
                    "Select library location",
                    library_->text());

            if (!location.isEmpty())
                library_->setText(location);
        });

    general->addRow("Library location:", libraryRow);

    startup_ = new QCheckBox("Start at login");
    startup_->setChecked(preferences.startAtLogin);

    autoConnect_ = new QCheckBox(
        "Automatically connect at startup");

    autoConnect_->setChecked(preferences.autoConnect);

    general->addRow(startup_);
    general->addRow(autoConnect_);



    addField(
        general, "Refresh interval (seconds):",
        {"catalog", "refresh_interval_seconds"});

    // System
    auto* system = makeTab("System");
    ramBytes_ = physicalRamBytes();
    const auto recommended = recommendedCacheMiB(ramBytes_);
    system->addRow("Detected RAM:", new QLabel(ramBytes_
        ? QString::number(double(ramBytes_) / (1024 * 1024 * 1024), 'f', 2) + " GiB"
        : "Unavailable"));
    system->addRow("Recommended cache size:", new QLabel(recommended
        ? QString::number(recommended) + " MiB" : "Unavailable"));
    automaticCache_ = new QCheckBox("Automatically allocate cache");
    automaticCache_->setChecked(preferences.automaticCache);
    automaticCache_->setEnabled(!connected_);
    system->addRow(automaticCache_);
    addField(system, "Maximum cache size (MiB):", {"cache", "max_size_mib"});
    cacheSize_ = fields_.last().input;
    cacheWarning_ = new QLabel;
    cacheWarning_->setWordWrap(true);
    system->addRow(cacheWarning_);
    system->addRow(new QLabel("Cache changes take effect when reconnecting."));
    connect(automaticCache_, &QCheckBox::toggled, this, [this](bool automatic) {
        if (automatic && ramBytes_)
            cacheSize_->setText(QString::number(recommendedCacheMiB(ramBytes_)));
        updateCacheWarning();
    });
    connect(cacheSize_, &QLineEdit::textChanged, this, [this] { updateCacheWarning(); });

    // Status and buttons

    status_ = new QLabel;
    status_->setWordWrap(true);
    status_->setTextFormat(Qt::PlainText);

    if (connected_) {
        status_->setText(
            "Disconnect before changing engine settings, "
            "credentials or library location.");
    }

    layout->addWidget(status_);

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Save |
        QDialogButtonBox::Cancel);

    auto* reset = buttons->addButton(
        "Restore Engine Defaults",
        QDialogButtonBox::ResetRole);

    reset->setEnabled(!connected_);

    connect(
        reset, &QPushButton::clicked,
        this, &SettingsDialog::resetEngineSettings);

    connect(
        buttons, &QDialogButtonBox::accepted,
        this, &SettingsDialog::save);

    connect(
        buttons, &QDialogButtonBox::rejected,
        this, &QDialog::reject);

    layout->addWidget(buttons);

    populateFields();
    if (!connected_ && automaticCache_->isChecked() && ramBytes_)
        cacheSize_->setText(QString::number(recommendedCacheMiB(ramBytes_)));
    updateCacheWarning();
}

QJsonValue SettingsDialog::valueAt(
    const QJsonObject& object,
    const QStringList& path)
{
    QJsonValue value(object);

    for (const auto& key : path)
        value = value.toObject().value(key);

    return value;
}

void SettingsDialog::setValueAt(
    QJsonObject& object,
    const QStringList& path,
    const QJsonValue& value)
{
    if (path.size() == 1) {
        object.insert(path.first(), value);
        return;
    }

    auto child = object.value(path.first()).toObject();

    setValueAt(child, path.mid(1), value);

    object.insert(path.first(), child);
}

void SettingsDialog::loadEngineSettings()
{
    const auto json = engine_.getSettings();

    QJsonParseError error;

    const auto document = QJsonDocument::fromJson(
        QByteArray::fromStdString(json), &error);

    if (error.error != QJsonParseError::NoError ||
        !document.isObject()) {

        throw std::runtime_error(
            "Engine returned invalid settings JSON");
    }

    engineSettings_ = document.object();
}

void SettingsDialog::addField(
    QFormLayout* form,
    const QString& label,
    const QStringList& path)
{
    Field field;
    field.path = path;

    const auto value = valueAt(engineSettings_, path);

    if (value.isUndefined()) {
        throw std::runtime_error(
            "Missing engine setting: " +
            path.join('.').toStdString());
    }

    if (value.isBool()) {
        field.checkbox = new QCheckBox;
        field.checkbox->setEnabled(!connected_);

        form->addRow(label, field.checkbox);

    } else {
        field.input = new QLineEdit;
        field.input->setReadOnly(connected_);

        form->addRow(label, field.input);
    }

    fields_.append(field);
}

void SettingsDialog::populateFields()
{
    for (const auto& field : fields_) {
        const auto value =
            valueAt(engineSettings_, field.path);

        if (field.checkbox) {
            field.checkbox->setChecked(value.toBool());
            continue;
        }

        // Preserve JSON types rather than implementing
        // independent engine configuration rules.
        QJsonArray wrapper;
        wrapper.append(value);

        auto text = QJsonDocument(wrapper).toJson(
            QJsonDocument::Compact);

        text = text.mid(1, text.size() - 2);

        field.input->setText(
            QString::fromUtf8(text));
    }
}

LoginDetails SettingsDialog::preferences() const
{
    auto result = originalPreferences_;

    result.password.clear();

    result.libraryLocation =
        QDir::cleanPath(library_->text().trimmed());

    result.startAtLogin = startup_->isChecked();
    result.autoConnect = autoConnect_->isChecked();
    result.automaticCache = automaticCache_->isChecked();

    return result;
}

bool SettingsDialog::changeCredentialsRequested() const
{
    return changeCredentials_;
}

void SettingsDialog::save()
{
    if (!QDir::isAbsolutePath(
            library_->text().trimmed())) {

        status_->setText(
            "Select an absolute library location.");

        return;
    }

    try {
        if (!connected_) {
            bool valid = false;
            const auto budget = cacheSize_->text().toULongLong(&valid);
            if (!valid || !budget || budget > 9007199254740991ULL)
                throw std::runtime_error("Enter a valid positive whole cache size.");
            if (!automaticCache_->isChecked() && ramBytes_ &&
                double(budget) * 1048576.0 >= double(ramBytes_) &&
                QMessageBox::warning(this, "High cache allocation",
                    "The cache meets or exceeds physical RAM. This may cause swapping or application termination. Continue?",
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            QJsonObject updated;

            for (const auto& field : fields_) {
                QJsonValue value;

                if (field.checkbox) {
                    value = field.checkbox->isChecked();

                } else {
                    QJsonParseError error;

                    const auto document =
                        QJsonDocument::fromJson(
                            "[" +
                            field.input->text()
                                .trimmed().toUtf8() +
                            "]",
                            &error);

                    if (error.error !=
                            QJsonParseError::NoError ||
                        !document.isArray() ||
                        document.array().size() != 1) {

                        throw std::runtime_error(
                            "Invalid value: " +
                            field.path.join('.').toStdString());
                    }

                    value = document.array().at(0);
                }

                if (value != valueAt(
                        engineSettings_, field.path)) {

                    setValueAt(
                        updated, field.path, value);
                }
            }

            if (!updated.isEmpty()) {
                const auto json =
                    QJsonDocument(updated).toJson(
                        QJsonDocument::Compact);

                engine_.setSettings(json.toStdString());

                loadEngineSettings();
            }
        }

        accept();

    } catch (const std::exception& error) {
        status_->setText(
            QString::fromUtf8(error.what()));
    }
}

void SettingsDialog::updateCacheWarning()
{
    cacheSize_->setReadOnly(connected_ || automaticCache_->isChecked());
    bool valid = false;
    const auto budget = cacheSize_->text().toULongLong(&valid);
    QString message;
    QColor color;
    if (!valid || !budget) {
        message = "Enter a positive whole number.";
        color = QColor("#dc3545");
    } else if (!ramBytes_) {
        message = "RAM detection unavailable; cache safety cannot be assessed.";
        color = QColor("#e67e22");
    } else {
        const double percent = double(budget) * 104857600.0 / double(ramBytes_);
        if (percent >= 100) {
            color = QColor("#dc3545");
            message = percent > 100 ? "Exceeds physical RAM." : "Maximum physical RAM reached.";
            message += " Risk of swapping or application termination.";
        } else if (percent > 50) {
            color = QColor("#e67e22");
            message = "High allocation; may leave insufficient RAM for other applications.";
        } else if (percent > 25) {
            color = QColor("#c49a00");
            message = "Above recommended allocation.";
        } else {
            color = QColor("#22a06b");
            message = "Recommended allocation.";
        }
        message = QString::number(percent, 'f', 1) + "% of RAM. " + message;
    }
    auto palette = cacheWarning_->palette();
    palette.setColor(QPalette::WindowText, color);
    cacheWarning_->setPalette(palette);
    auto inputPalette = cacheSize_->palette();
    inputPalette.setColor(QPalette::Text, color);
    cacheSize_->setPalette(inputPalette);
    cacheWarning_->setText(message);
}

void SettingsDialog::resetEngineSettings()
{
    if (connected_)
        return;

    const auto answer = QMessageBox::question(
        this,
        "Restore Engine Defaults",
        "Restore and immediately save all engine "
        "settings to their defaults?\n\n"
        "Desktop preferences and saved credentials "
        "will not be changed.",
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);

    if (answer != QMessageBox::Yes)
        return;

    try {
        engine_.resetSettings();

        loadEngineSettings();
        populateFields();
        if (automaticCache_->isChecked() && ramBytes_)
            cacheSize_->setText(QString::number(recommendedCacheMiB(ramBytes_)));
        updateCacheWarning();

        status_->setText(
            "Engine defaults restored and saved.");

    } catch (const std::exception& error) {
        status_->setText(
            QString::fromUtf8(error.what()));
    }
}

}
