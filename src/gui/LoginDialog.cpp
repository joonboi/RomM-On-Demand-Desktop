#include "LoginDialog.hpp"

#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QPainter>
#include <QSvgRenderer>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace desktop {

LoginDialog::LoginDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle("RomM-On-Demand Desktop");
    setMinimumWidth(440);

    auto* layout = new QVBoxLayout(this);

    auto* logo = new QLabel;
    QSvgRenderer renderer(QStringLiteral(":/icons/connected.svg"));
    const qreal dpr = devicePixelRatioF();
    QPixmap artwork(qRound(192 * dpr), qRound(192 * dpr));
    artwork.setDevicePixelRatio(dpr);
    artwork.fill(Qt::transparent);
    QSizeF fitted = renderer.viewBoxF().size();
    if (!fitted.isEmpty()) {
        fitted.scale(QSizeF(176, 176), Qt::KeepAspectRatio);
        QPainter painter(&artwork);
        renderer.render(&painter, QRectF(
            (192 - fitted.width()) / 2, (192 - fitted.height()) / 2,
            fitted.width(), fitted.height()));
    }
    logo->setPixmap(artwork);
    logo->setMinimumSize(192, 192);
    logo->setAlignment(Qt::AlignCenter);
    layout->addWidget(logo);

    auto* title = new QLabel("<h2>RomM On-Demand</h2>");
    title->setAlignment(Qt::AlignCenter);
    layout->addWidget(title);

    auto* description = new QLabel(
        "Connect to your RomM server");
    description->setAlignment(Qt::AlignCenter);
    layout->addWidget(description);

    firstConnectionNotice_ = new QLabel(
        "<b>First-time connection</b><br>"
        "Your first connection may take a few minutes, "
        "depending on the size of your RomM library. "
        "Subsequent connections will be much faster "
        "because your library catalog is stored locally.");

    firstConnectionNotice_->setWordWrap(true);
    firstConnectionNotice_->setAlignment(Qt::AlignCenter);
    firstConnectionNotice_->setMaximumWidth(440);

    layout->addWidget(firstConnectionNotice_);

    auto* form = new QFormLayout;

    server_ = new QLineEdit;
    server_->setPlaceholderText("romm.example.com");

    username_ = new QLineEdit;

    password_ = new QLineEdit;
    password_->setEchoMode(QLineEdit::Password);

    auto* showPassword = new QCheckBox("Show password");

    QObject::connect(
        showPassword, &QCheckBox::toggled,
        password_, [this](bool visible) {
            password_->setEchoMode(
                visible ? QLineEdit::Normal
                        : QLineEdit::Password);
        });

    library_ = new QLineEdit(
        QDir::home().filePath("RomM_Library_Native"));

    browse_ = new QPushButton("Browse...");

    auto* libraryRow = new QHBoxLayout;
    libraryRow->addWidget(library_);
    libraryRow->addWidget(browse_);

    QObject::connect(
        browse_, &QPushButton::clicked, this, [this] {
            const auto location =
                QFileDialog::getExistingDirectory(
                    this, "Select library location",
                    library_->text());

            if (!location.isEmpty())
                library_->setText(location);
        });

    form->addRow("Server:", server_);
    form->addRow("Username:", username_);
    form->addRow("Password:", password_);
    form->addRow(QString(), showPassword);
    form->addRow("Library:", libraryRow);

    layout->addLayout(form);

    startup_ = new QCheckBox("Start at login");
    autoConnect_ = new QCheckBox(
        "Automatically connect at startup");

    autoConnect_->setChecked(true);

    layout->addWidget(startup_);
    layout->addWidget(autoConnect_);

    status_ = new QLabel;
    status_->setWordWrap(true);
    status_->setTextFormat(Qt::PlainText);
    layout->addWidget(status_);

    auto* buttons = new QHBoxLayout;

    test_ = new QPushButton("Test Connection");
    connect_ = new QPushButton("Save && Connect");

    connect_->setDefault(true);

    buttons->addWidget(test_);
    buttons->addWidget(connect_);

    layout->addLayout(buttons);

    QObject::connect(
        test_, &QPushButton::clicked,
        this, &LoginDialog::testRequested);

    QObject::connect(
        connect_, &QPushButton::clicked,
        this, &LoginDialog::connectRequested);
}

LoginDetails LoginDialog::details() const
{
    return {
        server_->text().trimmed(),
        username_->text(),
        password_->text(),
        library_->text().trimmed(),
        startup_->isChecked(),
        autoConnect_->isChecked(),
        automaticCache_
    };
}

void LoginDialog::setDetails(const LoginDetails& details)
{
    automaticCache_ = details.automaticCache;
    server_->setText(details.server);
    username_->setText(details.username);
    password_->clear();
    library_->setText(details.libraryLocation);
    startup_->setChecked(details.startAtLogin);
    autoConnect_->setChecked(details.autoConnect);
}

void LoginDialog::setSavedConnectionAvailable(bool available)
{
    firstConnectionNotice_->setVisible(!available);

    password_->setPlaceholderText(
        available
            ? "Leave blank to use saved credentials"
            : QString());
}

void LoginDialog::setBusy(bool busy)
{
    server_->setEnabled(!busy);
    username_->setEnabled(!busy);
    password_->setEnabled(!busy);
    library_->setEnabled(!busy);
    browse_->setEnabled(!busy);
    startup_->setEnabled(!busy);
    autoConnect_->setEnabled(!busy);
    test_->setEnabled(!busy);
    connect_->setEnabled(!busy);
}

void LoginDialog::setStatus(const QString& message)
{
    status_->setText(message);
}

void LoginDialog::clearPassword()
{
    password_->clear();
}

}
