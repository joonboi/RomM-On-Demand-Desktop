#pragma once
#include <QObject>
class QApplication;
namespace desktop {
class DockVisibility final : public QObject {
public:
    explicit DockVisibility(QApplication& app);
protected:
    bool eventFilter(QObject*, QEvent*) override;
private:
    void update();
    bool pending_ = false;
};
}
