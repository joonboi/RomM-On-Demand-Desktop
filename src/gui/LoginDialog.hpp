#pragma once

#include <QDialog>
#include <QString>

class QLineEdit;
class QCheckBox;
class QPushButton;
class QLabel;

namespace desktop {

struct LoginDetails {
    QString server;
    QString username;
    QString password;
    QString libraryLocation;
    bool startAtLogin = false;
    bool autoConnect = true;
    bool automaticCache = true;
};

class LoginDialog final : public QDialog {
    Q_OBJECT

public:
    explicit LoginDialog(QWidget* parent = nullptr);

    LoginDetails details() const;

    void setDetails(const LoginDetails& details);
    void setSavedConnectionAvailable(bool available);

    void setBusy(bool busy);
    void setStatus(const QString& message);
    void clearPassword();

signals:
    void testRequested();
    void connectRequested();

private:
    bool automaticCache_ = true;
    QLineEdit* server_;
    QLineEdit* username_;
    QLineEdit* password_;
    QLineEdit* library_;
    QCheckBox* startup_;
    QCheckBox* autoConnect_;
    QPushButton* browse_;
    QPushButton* test_;
    QPushButton* connect_;
    QLabel* firstConnectionNotice_;
    QLabel* status_;
};

}
