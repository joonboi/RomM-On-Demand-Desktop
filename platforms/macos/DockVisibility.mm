#import <AppKit/AppKit.h>
#include "DockVisibility.hpp"
#include <QApplication>
#include <QBuffer>
#include <QIcon>
#include <QPixmap>
#include <QEvent>
#include <QTimer>
#include <QWidget>

namespace desktop {
DockVisibility::DockVisibility(QApplication& app)
{
    app.installEventFilter(this);
    update();
}
bool DockVisibility::eventFilter(QObject* object, QEvent* event)
{
    auto* widget = qobject_cast<QWidget*>(object);
    if (widget && widget->isWindow() &&
        (event->type() == QEvent::Show || event->type() == QEvent::Hide ||
         event->type() == QEvent::Close || event->type() == QEvent::Destroy)) {
        if (!pending_) {
            pending_ = true;
            QTimer::singleShot(0, this, [this] { pending_ = false; update(); });
        }
    }
    return false;
}
void DockVisibility::update()
{
    bool visible = false;
    for (auto* widget : QApplication::topLevelWidgets()) {
        const auto type = widget->windowType();
        if (widget->isVisible() && (type == Qt::Window || type == Qt::Dialog ||
                                    type == Qt::Sheet || type == Qt::Tool)) {
            visible = true;
            break;
        }
    }
    const auto policy = visible ? NSApplicationActivationPolicyRegular
                                : NSApplicationActivationPolicyAccessory;
    if ([NSApp activationPolicy] != policy)
        [NSApp setActivationPolicy:policy];
    if (visible) {
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        if (QIcon(":/icons/connected.svg").pixmap(512, 512).save(&buffer, "PNG")) {
            NSData* data = [NSData dataWithBytes:png.constData() length:png.size()];
            NSImage* icon = [[NSImage alloc] initWithData:data];
            if (icon) [NSApp setApplicationIconImage:icon];
#if !__has_feature(objc_arc)
            [icon release];
#endif
        }
    }
}
}
