#pragma once

#include <QDialog>
#include <QJsonObject>
#include <QStringList>
#include <QVector>

#include "LoginDialog.hpp"

class QCheckBox;
class QLineEdit;
class QLabel;
class QPushButton;
class QFormLayout;
class QWidget;

namespace desktop {

class EngineClient;

class SettingsDialog final : public QDialog {
public:
    SettingsDialog(
        EngineClient& engine,
        const LoginDetails& preferences,
        bool connected,
        bool savedConnection,
        QWidget* parent = nullptr);

    LoginDetails preferences() const;
    bool changeCredentialsRequested() const;

private:
    struct Field {
        QStringList path;
        QLineEdit* input = nullptr;
        QCheckBox* checkbox = nullptr;
    };

    void addField(
        QFormLayout* form,
        const QString& label,
        const QStringList& path);

    void loadEngineSettings();
    void populateFields();
    void save();
    void resetEngineSettings();

    static QJsonValue valueAt(
        const QJsonObject& object,
        const QStringList& path);

    static void setValueAt(
        QJsonObject& object,
        const QStringList& path,
        const QJsonValue& value);

    EngineClient& engine_;
    LoginDetails originalPreferences_;
    bool connected_;
    bool changeCredentials_ = false;

    QJsonObject engineSettings_;
    QVector<Field> fields_;

    QLineEdit* library_;
    QCheckBox* startup_;
    QCheckBox* autoConnect_;
    QLabel* status_;
    QCheckBox* automaticCache_;
    QLineEdit* cacheSize_;
    QLabel* cacheWarning_;
    quint64 ramBytes_ = 0;
    void updateCacheWarning();
};

}
