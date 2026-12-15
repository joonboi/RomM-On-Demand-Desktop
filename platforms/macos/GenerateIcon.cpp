#include <QCoreApplication>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>
#include <QDebug>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 3) return 1;
    QSvgRenderer renderer(QString::fromLocal8Bit(argv[1]));
    if (!renderer.isValid() || renderer.viewBoxF().isEmpty()) return 2;
    QDir folder(QString::fromLocal8Bit(argv[2]));
    if (!QDir().mkpath(folder.absolutePath())) return 3;
    for (int size : {16, 32, 128, 256, 512}) {
        for (int scale : {1, 2}) {
            const int pixels = size * scale;
            QImage image(pixels, pixels, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            QSizeF fit = renderer.viewBoxF().size();
            fit.scale(QSizeF(pixels * 0.9, pixels * 0.9), Qt::KeepAspectRatio);
            renderer.render(&painter, QRectF((pixels-fit.width())/2,
                (pixels-fit.height())/2, fit.width(), fit.height()));
            painter.end();
            const QString name = QString("icon_%1x%1%2.png").arg(size)
                .arg(scale == 2 ? "@2x" : "");
            if (!image.save(folder.filePath(name))) return 4;
        }
    }
    return 0;
}
