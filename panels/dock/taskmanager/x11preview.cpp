// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "x11preview.h"

#include "appitem.h"
#include "taskmanager.h"
#include "taskmanagersettings.h"
#include "x11utils.h"
#include "x11windowmonitor.h"

#include <algorithm>
#include <cstdint>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <xcb/shape.h>

#include <DIconButton>
#include <QByteArray>
#include <QCache>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QEvent>
#include <QFile>
#include <QHash>
#include <QIcon>
#include <QLayout>
#include <QLoggingCategory>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QScreen>
#include <QTimer>
#include <QVariantAnimation>
#include <QWindow>

#include <DStyle>
#include <DPlatformHandle>
#include <DPlatformTheme>

#include <DWindowManagerHelper>
#include <DGuiApplicationHelper>

Q_LOGGING_CATEGORY(x11WindowPreview, "org.deepin.dde.shell.dock.taskmanager.x11WindowPreview")

#define PREVIEW_TITLE_HEIGHT 24
#define PREVIEW_TITLE_BOTTOMMARGIN 8
#define PREVIEW_CONTENT_HEIGHT 118
#define PREVIEW_CONTENT_MAX_WIDTH 240
#define PREVIEW_CONTENT_MIN_WIDTH 80
#define PREVIEW_CONTENT_MARGIN 10
#define PREVIEW_CONTAINER_MARGIN 10
#define PREVIEW_HOVER_BORDER 4
#define PREVIEW_MINI_WIDTH 140
#define PREVIEW_WINDOW_DELAY 300
#define PREVIEW_SHADOW_RADIUS 12
#define PREVIEW_SHADOW_OFFSET 4
#define PREVIEW_HOVER_BORDER_COLOR QColor(0, 0, 0, 255 * 0.2)
#define PREVIEW_HOVER_BORDER_COLOR_DARK_MODE QColor(255, 255, 255, 255 * 0.3)
#define PREVIEW_BACKGROUND_COLOR QColor(0, 0, 0, 255 * 0.05)
#define PREVIEW_BACKGROUND_COLOR_DARK_MODE QColor(255, 255, 255, 255 * 0.05)
#define WM_HELPER DWindowManagerHelper::instance()

DGUI_USE_NAMESPACE

namespace dock {

static QSize calSize(const QSize &imageSize);

// Captures are stored already scaled to their thumbnail size: full-resolution
// pixmaps cost tens of MB each and were rescaled on every paint.
static QHash<uint32_t, QPixmap> s_windowPreviewCache;
// Failed captures are remembered briefly so paint()/sizeHint() don't issue a
// blocking D-Bus call (up to the pipe timeout) on every repaint.
static QHash<uint32_t, qint64> s_failedPreviewCache;
struct PlaceholderPixmap
{
    qreal devicePixelRatio;
    QPixmap pixmap;
};
// Keyed by icon string, which can be a large base64 image provided by the
// window, so the cache is bounded by the memory of its keys and pixmaps.
static constexpr qsizetype kPlaceholderCacheMaxKiB = 8 * 1024;
static QCache<QString, PlaceholderPixmap> s_placeholderCache(kPlaceholderCacheMaxKiB);
static QString s_placeholderIconTheme;
static constexpr qint64 kFailedPreviewRetryMs = 1000;

static QSize logicalSize(const QPixmap &pixmap)
{
    return pixmap.size() / pixmap.devicePixelRatio();
}

static void removeCachedPreview(uint32_t winId)
{
    s_windowPreviewCache.remove(winId);
    s_failedPreviewCache.remove(winId);
}

static void clearPreviewCaches()
{
    s_windowPreviewCache.clear();
    s_failedPreviewCache.clear();
    s_placeholderCache.clear();
}

static QPixmap captureWindowPreview(uint32_t winId, qreal dpr);

QPixmap fetchWindowPreview(const uint32_t &winId, qreal dpr)
{
    // TODO: check kwin is load screenshot plugin
    if (!WM_HELPER->hasComposite())
        return QPixmap();

    const auto cached = s_windowPreviewCache.constFind(winId);
    if (cached != s_windowPreviewCache.cend() && qFuzzyCompare(cached->devicePixelRatio(), dpr))
        return cached.value();

    const auto failed = s_failedPreviewCache.constFind(winId);
    if (failed != s_failedPreviewCache.cend()
        && QDateTime::currentMSecsSinceEpoch() - failed.value() < kFailedPreviewRetryMs)
        return QPixmap();

    QPixmap pixmap = captureWindowPreview(winId, dpr);
    if (pixmap.isNull()) {
        // Stamp after the capture: a failure can take up to the pipe timeout,
        // which would otherwise already exceed the retry delay.
        s_failedPreviewCache.insert(winId, QDateTime::currentMSecsSinceEpoch());
    } else {
        s_failedPreviewCache.remove(winId);
        s_windowPreviewCache.insert(winId, pixmap);
    }
    return pixmap;
}

static QPixmap captureWindowPreview(uint32_t winId, qreal dpr)
{
    // pipe read write fd
    int fd[2];

    if (pipe2(fd, O_CLOEXEC) < 0) {
        qDebug() << "failed to create pipe";
        return QPixmap();
    }

    // A plain method call avoids the synchronous introspection QDBusInterface
    // performs every time it is constructed.
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"),
                                                  QStringLiteral("/org/kde/KWin/ScreenShot2"),
                                                  QStringLiteral("org.kde.KWin.ScreenShot2"),
                                                  QStringLiteral("CaptureWindow"));
    // 第二个参数，需要截图的选项
    QVariantMap option;
    option["include-decoration"] = true;
    option["include-cursor"] = false;
    option["native-resolution"] = true;
    // 参数：winID或者UUID、截图选项、文件描述符
    message << QString::number(winId) << option << QVariant::fromValue(QDBusUnixFileDescriptor(fd[1]));

    QDBusReply<QVariantMap> reply = QDBusConnection::sessionBus().call(message, QDBus::Block);

    // close write
    ::close(fd[1]);

    if (!reply.isValid()) {
        ::close(fd[0]);
        qDebug() << "get current workspace background error: " << reply.error().message();
        return QPixmap();
    }

    QVariantMap imageInfo = reply.value();
    int imageWidth = imageInfo.value("width").toUInt();
    int imageHeight = imageInfo.value("height").toUInt();
    int imageStride = imageInfo.value("stride").toUInt();
    int imageFormat = imageInfo.value("format").toUInt();

    if (imageWidth <= 1 || imageHeight <= 1) {
        ::close(fd[0]);
        return QPixmap();
    }

    QImage::Format qimageFormat = static_cast<QImage::Format>(imageFormat);

    // imageStride 是每行实际字节数（含内存对齐 padding），必须用它而非 width*bpp/8
    qsizetype expectedSize = static_cast<qsizetype>(imageHeight) * imageStride;
    QByteArray fileContent(expectedSize, Qt::Uninitialized);
    qsizetype totalRead = 0;

    // 用 poll() + 超时保护替代阻塞的 QFile::read()：
    // 若 KWin 内部异常（持有写端但不写也不关），read() 会永久阻塞；
    // poll() 超时后直接放弃，避免主线程（此处为正常 UI 线程上下文）死锁。
    constexpr int kTimeoutMs = 5000;
    while (totalRead < expectedSize) {
        struct pollfd pfd{fd[0], POLLIN, 0};
        int ret = ::poll(&pfd, 1, kTimeoutMs);
        if (ret == 0) {
            qWarning(x11WindowPreview) << "fetchWindowPreview: pipe read timeout, KWin may have stalled";
            break;
        }
        if (ret < 0) {
            qWarning(x11WindowPreview) << "fetchWindowPreview: poll error:" << strerror(errno);
            break;
        }
        if (pfd.revents & (POLLERR | POLLNVAL)) {
            qWarning(x11WindowPreview) << "fetchWindowPreview: pipe error, revents=" << pfd.revents;
            break;
        }
        // POLLHUP（写端已关闭 EOF）：继续读出剩余数据，下次 read 返回 0 退出
        ssize_t n = ::read(fd[0], fileContent.data() + totalRead, expectedSize - totalRead);
        if (n <= 0) {
            if (n < 0)
                qWarning(x11WindowPreview) << "fetchWindowPreview: read error:" << strerror(errno);
            break; // n==0: EOF
        }
        totalRead += n;
    }

    ::close(fd[0]);

    if (totalRead < expectedSize) {
        qWarning(x11WindowPreview) << "fetchWindowPreview: incomplete data, got" << totalRead << "/ expected" << expectedSize;
        return QPixmap();
    }

    const QImage image(reinterpret_cast<const uchar *>(fileContent.constData()),
                       imageWidth, imageHeight, imageStride, qimageFormat);
    if (image.isNull())
        return QPixmap();

    // Scale once to the size the thumbnail is drawn at (in device pixels).
    const QSize thumbnailSize = calSize(image.size()) * dpr;
    QPixmap pixmap = QPixmap::fromImage(image.size() == thumbnailSize
        ? image.copy()
        : image.scaled(thumbnailSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    pixmap.setDevicePixelRatio(dpr);
    return pixmap;
}

static QSize calSize(const QSize &imageSize)
{
    qreal factor = 1.0f;
    if (imageSize.height() > PREVIEW_CONTENT_HEIGHT) {
        factor = qreal(PREVIEW_CONTENT_HEIGHT) / imageSize.height();
    }
    if (imageSize.width() * factor > PREVIEW_CONTENT_MAX_WIDTH) {
        factor = qreal(PREVIEW_CONTENT_MAX_WIDTH) / imageSize.width();
    }

    return imageSize.scaled(imageSize * factor, Qt::KeepAspectRatio);
}

static QPixmap previewPlaceholderPixmap(const QModelIndex &index, qreal dpr)
{
    QVariant iconData = index.data(TaskManager::WinIconRole);
    if (iconData.toString().isEmpty())
        iconData = index.data(TaskManager::IconNameRole);
    const QString iconString = iconData.toString();
    if (iconString.isEmpty())
        return {};

    // Decoding base64 / looking up the icon theme is too slow to repeat per paint.
    const QString iconTheme = QIcon::themeName();
    if (s_placeholderIconTheme != iconTheme) {
        s_placeholderCache.clear();
        s_placeholderIconTheme = iconTheme;
    }
    const auto cached = s_placeholderCache.object(iconString);
    if (cached && qFuzzyCompare(cached->devicePixelRatio, dpr))
        return cached->pixmap;

    const QSize placeholderSize(PREVIEW_CONTENT_HEIGHT / 2, PREVIEW_CONTENT_HEIGHT / 2);
    QPixmap pixmap;
    const int base64Pos = iconString.indexOf(QLatin1String("base64,"));
    if (base64Pos >= 0) {
        if (pixmap.loadFromData(QByteArray::fromBase64(iconString.mid(base64Pos + 7).toLatin1()))) {
            pixmap = pixmap.scaled(placeholderSize * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            pixmap.setDevicePixelRatio(dpr);
        }
    } else {
        pixmap = QIcon::fromTheme(iconString).pixmap(placeholderSize, dpr);
    }
    const qsizetype bytes = iconString.size() * qsizetype(sizeof(QChar))
        + qsizetype(pixmap.width()) * pixmap.height() * pixmap.depth() / 8;
    s_placeholderCache.insert(iconString, new PlaceholderPixmap{dpr, pixmap}, bytes / 1024 + 1);
    return pixmap;
}

static void paintThumbnail(QPainter *painter, const QRect &rect, const QPixmap &pixmap, int radius, bool dark)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(dark ? PREVIEW_BACKGROUND_COLOR_DARK_MODE : PREVIEW_BACKGROUND_COLOR);
    painter->drawRoundedRect(rect.adjusted(PREVIEW_HOVER_BORDER, PREVIEW_HOVER_BORDER,
                                           -PREVIEW_HOVER_BORDER, -PREVIEW_HOVER_BORDER), radius, radius);

    if (!pixmap.isNull()) {
        const QSize size = calSize(logicalSize(pixmap));
        const QRect imageRect(rect.topLeft() + QPoint((rect.width() - size.width()) / 2,
                                                      (rect.height() - size.height()) / 2), size);
        QPainterPath clip;
        clip.addRoundedRect(imageRect, radius, radius);
        painter->save();
        painter->setClipPath(clip, Qt::IntersectClip);
        painter->drawPixmap(imageRect, pixmap);
        painter->restore();
        painter->setPen(dark ? QColor(255, 255, 255, 255 * 0.1) : QColor(0, 0, 0, 255 * 0.1));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(imageRect, radius, radius);
    }
    painter->restore();
}

class PreviewsListView : public QListView
{
public:
    using QListView::QListView;

    struct Thumbnail {
        uint32_t id;
        QRect rect;
        QPixmap picture;
        qreal opacity = 1;
    };

    QList<Thumbnail> thumbnails(qreal dpr) const
    {
        QList<Thumbnail> thumbnails;
        if (!model())
            return thumbnails;
        const QPoint offset = viewport()->mapTo(parentWidget(), QPoint());
        for (int row = 0; row < model()->rowCount(); ++row) {
            const auto index = model()->index(row, 0);
            const QRect rect = visualRect(index);
            if (!rect.intersects(viewport()->rect()))
                continue;
            const auto id = index.data(TaskManager::WinIdRole).toUInt();
            QPixmap picture = s_windowPreviewCache.value(id);
            if (picture.isNull()) {
                for (const auto &thumbnail : m_thumbnails) {
                    if (thumbnail.id == id && !thumbnail.picture.isNull()) {
                        picture = thumbnail.picture;
                        break;
                    }
                }
            }
            if (picture.isNull())
                picture = previewPlaceholderPixmap(index, dpr);
            thumbnails.append({ id, rect.translated(offset), picture });
        }
        return thumbnails;
    }

    bool matches(const QList<Thumbnail> &next) const
    {
        return std::equal(m_thumbnails.cbegin(), m_thumbnails.cend(), next.cbegin(), next.cend(),
                          [](const auto &a, const auto &b) { return a.id == b.id && a.rect == b.rect; });
    }

    bool isTransitioning() const { return !m_motions.isEmpty(); }
    bool shouldMoveThumbnails(const QList<Thumbnail> &next) const
    {
        if (m_thumbnails.isEmpty() || next.isEmpty())
            return false;
        if (isTransitioning() || m_thumbnails.size() != next.size())
            return true;
        for (int i = 0; i < next.size(); ++i) {
            if (m_thumbnails[i].id != next[i].id)
                return true;
        }
        return false;
    }

    void setThumbnails(QList<Thumbnail> next, bool animate, qreal progress, const QSize &frameSize)
    {
        auto previous = animate ? m_thumbnails : QList<Thumbnail>();
        if (animate && isTransitioning()) {
            previous.clear();
            const QRect clip = thumbnailClip(frameSize);
            for (const auto &motion : m_motions) {
                auto thumbnail = motion.at(progress, clip);
                if (thumbnail.opacity > 0)
                    previous.append(std::move(thumbnail));
            }
        }
        m_thumbnails = std::move(next);
        if (previous.isEmpty() || m_thumbnails.isEmpty()) {
            finishTransition();
            return;
        }

        // Preserve windows by identity before reusing slots for a different app.
        QList<int> assigned(m_thumbnails.size(), -1);
        QList<QRect> destinations(previous.size());
        for (int i = 0; i < m_thumbnails.size(); ++i) {
            for (int j = 0; j < previous.size(); ++j) {
                if (previous[j].id != m_thumbnails[i].id)
                    continue;
                assigned[i] = j;
                destinations[j] = m_thumbnails[i].rect;
                break;
            }
        }

        m_motions.clear();
        int spare = 0;
        for (int i = 0; i < m_thumbnails.size(); ++i) {
            const auto &target = m_thumbnails[i];
            int slot = assigned[i];
            if (slot < 0) {
                while (spare < destinations.size() && destinations[spare].isValid())
                    ++spare;
                if (spare < destinations.size())
                    slot = spare;
            }
            if (slot >= 0) {
                destinations[slot] = target.rect;
                m_motions.append({ previous[slot], target });
            } else {
                auto entering = target;
                entering.rect.moveTopLeft(previous.last().rect.topLeft());
                entering.opacity = 0;
                m_motions.append({ entering, target });
            }
        }

        // Align the right edges so different slot widths don't leave a gap
        // between the last departing thumbnail and the shrinking frame.
        QRect collapseTo = m_thumbnails.first().rect;
        for (int i = 0; i < previous.size(); ++i) {
            if (destinations[i].isValid()) {
                collapseTo = destinations[i];
            } else {
                auto leaving = previous[i];
                if (flow() == LeftToRight)
                    leaving.rect.moveTopRight(collapseTo.topRight());
                else
                    leaving.rect.moveTopLeft(collapseTo.topLeft());
                leaving.opacity = 0;
                m_motions.append({ previous[i], leaving });
            }
        }
        setVisible(false);
    }

    void finishTransition()
    {
        if (!isTransitioning())
            return;
        m_motions.clear();
        setVisible(true);
    }

    void clearThumbnails()
    {
        finishTransition();
        m_thumbnails.clear();
    }

    void paintTransition(QPainter *painter, const QRect &frame, qreal progress) const
    {
        const auto clip = thumbnailClip(frame.size());
        QRegion uncovered(clip);
        const bool dark = DGuiApplicationHelper::instance()->themeType() == DGuiApplicationHelper::DarkType;
        const int radius = DStyleHelper(style()).pixelMetric(DStyle::PM_FrameRadius);
        painter->save();
        painter->translate(frame.topLeft());
        for (const auto &motion : m_motions) {
            const auto thumbnail = motion.at(progress, clip);
            if (thumbnail.opacity <= 0 || !uncovered.intersects(thumbnail.rect))
                continue;
            painter->save();
            painter->setClipRegion(uncovered, Qt::IntersectClip);
            painter->setOpacity(thumbnail.opacity);
            paintThumbnail(painter, thumbnail.rect, thumbnail.picture, radius, dark);
            painter->restore();
            uncovered -= thumbnail.rect;
        }
        painter->restore();
    }

    QSize viewportSizeHint() const override
    {
        QSize size(0, 0);
        int count = model()->rowCount();
        for (int row = 0; row < count; row++) {
            QModelIndex index = model()->index(row, 0);

            QSize s = sizeHintForIndex(index);
            if (flow() == Flow::LeftToRight) {
                size.rwidth() += s.width();
                if (size.height() < s.height()) {
                    size.setHeight(s.height());
                }
            } else {
                size.rheight() += s.height();
                if (size.width() < s.width()) {
                    size.setWidth(s.width());
                }
            }
        }

        if (flow() == Flow::LeftToRight) {
            size.rwidth() += spacing() * count * 2;
            size.rheight() += spacing() * 2;
        } else {
            size.rheight() += spacing() * count * 2;
            size.rwidth() += spacing() * 2;
        }

        return size;
    }

private:
    struct Motion {
        Thumbnail from;
        Thumbnail to;

        Thumbnail at(qreal progress, const QRect &clip) const
        {
            const QPoint pos = from.rect.topLeft() + (to.rect.topLeft() - from.rect.topLeft()) * progress;
            // A reused slot keeps one picture until its wider replacement fits.
            const auto &picture = from.id != to.id && !clip.contains(QRect(pos, to.rect.size())) ? from : to;
            // Keep departing thumbnails visible while the frame shrinks.
            const qreal opacityProgress = to.opacity == 0 ? progress * progress : progress;
            const qreal opacity = from.opacity + (to.opacity - from.opacity) * opacityProgress;
            return { picture.id, QRect(pos, picture.rect.size()), picture.picture, opacity };
        }
    };

    QRect thumbnailClip(const QSize &size) const
    {
        const int top = viewport()->mapTo(parentWidget(), QPoint()).y();
        return QRect(QPoint(), size).adjusted(0, top, 0, PREVIEW_HOVER_BORDER - PREVIEW_CONTENT_MARGIN);
    }

    QList<Thumbnail> m_thumbnails;
    QList<Motion> m_motions;
};

// DockItemWindowModel 已移除，现在直接使用 HoverPreviewProxyModel

class AppItemWindowDeletegate : public QAbstractItemDelegate
{
private:
    QListView *m_listView;
    X11WindowPreviewContainer* m_parent;

public:
    AppItemWindowDeletegate(QListView *listview, X11WindowPreviewContainer *parent = nullptr) : QAbstractItemDelegate(parent)
    {
        m_listView = listview;
        m_listView->setObjectName("ListView");
        m_parent = parent;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto themeType = DGuiApplicationHelper::instance()->themeType();

        QRect hoverRect = option.rect;

        QPen pen;
        if (!TaskManagerSettings::instance()->showAppWindowList()
            && WM_HELPER->hasComposite() && WM_HELPER->hasBlurWindow()) {
            uint32_t winId = index.data(TaskManager::WinIdRole).toUInt();
            const int radius = DStyleHelper(m_listView->style()).pixelMetric(DStyle::PM_FrameRadius);
            const qreal dpr = m_parent->previewDevicePixelRatio();
            QPixmap pixmap = fetchWindowPreview(winId, dpr);
            if (pixmap.isNull())
                pixmap = previewPlaceholderPixmap(index, dpr);
            paintThumbnail(painter, option.rect, pixmap, radius,
                           themeType == DGuiApplicationHelper::DarkType);
            if (option.state.testFlag(QStyle::State_MouseOver)) {
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                QPainterPath path;
                path.addRoundedRect(option.rect.marginsRemoved(QMargins(2, 2, 2, 2)), radius + 2, radius + 2);
                pen.setWidth(PREVIEW_HOVER_BORDER);
                pen.setColor(themeType == DGuiApplicationHelper::DarkType ? PREVIEW_HOVER_BORDER_COLOR_DARK_MODE : PREVIEW_HOVER_BORDER_COLOR);
                painter->setPen(pen);
                painter->drawPath(path);
                painter->restore();
            }
        } else {
            auto rect = QRect((option.rect.left()),
                                    (option.rect.top()),
                                    PREVIEW_CONTENT_MAX_WIDTH + PREVIEW_HOVER_BORDER * 2,
                                    PREVIEW_TITLE_HEIGHT + PREVIEW_HOVER_BORDER * 2)
                                .marginsAdded(QMargins(-PREVIEW_HOVER_BORDER, -PREVIEW_HOVER_BORDER, -PREVIEW_HOVER_BORDER, -PREVIEW_HOVER_BORDER));
            auto text = QFontMetrics(m_parent->font())
                            .elidedText(index.data(TaskManager::WinTitleRole).toString(), Qt::TextElideMode::ElideRight, rect.width() - PREVIEW_TITLE_HEIGHT);
            painter->drawText(rect, text);

            if (option.state.testFlag(QStyle::State_MouseOver)) {
                hoverRect.setSize(QSize(PREVIEW_CONTENT_MAX_WIDTH + PREVIEW_HOVER_BORDER * 2, PREVIEW_TITLE_HEIGHT + PREVIEW_HOVER_BORDER * 2));
                hoverRect = hoverRect.marginsAdded(QMargins(-2, -2, -2, -2));

                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                painter->setPen(pen);
                painter->drawRect(hoverRect);
                painter->restore();
            }
        }

        if (!option.state.testFlag(QStyle::State_MouseOver)) {
            m_listView->closePersistentEditor(index);
            return;
        }
        m_listView->openPersistentEditor(index);
    }

    virtual QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        Q_UNUSED(option)
        if (TaskManagerSettings::instance()->showAppWindowList()
            || !WM_HELPER->hasComposite() || !WM_HELPER->hasBlurWindow()) {
            return QSize(PREVIEW_CONTENT_MAX_WIDTH + PREVIEW_HOVER_BORDER * 2, PREVIEW_TITLE_HEIGHT + PREVIEW_HOVER_BORDER * 2);
        }

        uint32_t winId = index.data(TaskManager::WinIdRole).toUInt();
        auto pixmap = fetchWindowPreview(winId, m_parent->previewDevicePixelRatio());
        int width = qBound(PREVIEW_CONTENT_MIN_WIDTH, calSize(logicalSize(pixmap)).width(), PREVIEW_CONTENT_MAX_WIDTH);
        return QSize(width, PREVIEW_CONTENT_HEIGHT) + QSize(PREVIEW_HOVER_BORDER * 2, PREVIEW_HOVER_BORDER * 2);
    }

    virtual QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto closeButton = new DIconButton(parent);
        closeButton->setObjectName("closewindowbutton");
        closeButton->setIcon(DDciIcon::fromTheme("close"));
        closeButton->setEnabledCircle(true);
        QPalette palette = closeButton->palette();

        QColor lightColor = palette.color(QPalette::Normal, QPalette::Light);
        QColor darkColor = palette.color(QPalette::Normal, QPalette::Dark);

        lightColor.setAlpha(255 * 0.6);
        darkColor.setAlpha(255 * 0.6);

        palette.setColor(QPalette::Light,  lightColor);
        palette.setColor(QPalette::Dark,  darkColor);
        closeButton->setPalette(palette);

        closeButton->setIconSize(QSize(16, 16));
        closeButton->setFixedSize(PREVIEW_TITLE_HEIGHT, PREVIEW_TITLE_HEIGHT);
        closeButton->move(option.rect.topRight() - QPoint(PREVIEW_TITLE_HEIGHT + 4, -5));
        closeButton->setVisible(true);

        connect(closeButton, &DToolButton::clicked, this, [this, index]() {
            uint32_t winId = index.data(TaskManager::WinIdRole).toUInt();

            removeCachedPreview(winId);
            X11Utils::instance()->closeWindow(winId);

            // 给一点时间让窗口关闭事件传播
            QTimer::singleShot(100, this, [this]() {
                if (m_listView->model()->rowCount() == 0) {
                    m_parent->hide();
                }
                // 大小更新现在由模型变化信号自动处理
            });
        });

        return closeButton;
    }
};

X11WindowPreviewContainer::X11WindowPreviewContainer(X11WindowMonitor *monitor, QWidget *parent)
    : DBlurEffectWidget(parent)
    , m_isPreviewEntered(false)
    , m_isDockPreviewCount(0)
    , m_monitor(monitor)
    , m_sourceModel(nullptr)
    , m_contentWidget(new QWidget(this))
    , m_titleWidget(new QWidget(m_contentWidget))
    , m_geometryAnimation(new QVariantAnimation(this))
    , m_previewDelayTimer(nullptr)
    , m_pendingPreviewWinId(0)
    , m_direction(0)
{
    m_geometryAnimation->setDuration(350);
    m_geometryAnimation->setEasingCurve(QEasingCurve::OutCubic);
    m_geometryAnimation->setStartValue(0.0);
    m_geometryAnimation->setEndValue(1.0);
    connect(m_geometryAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        if (m_geometryAnimation->state() != QAbstractAnimation::Running)
            return;
        const qreal progress = value.toReal();
        const QPoint pos = m_startFrame.topLeft() + (m_targetFrame.topLeft() - m_startFrame.topLeft()) * progress;
        const QSize size = m_startFrame.size() + (m_targetFrame.size() - m_startFrame.size()) * progress;
        const QRect frame(pos, size);
        if (frame != m_previewFrame)
            setPreviewFrame(frame);
        else if (m_view->isTransitioning())
            update(frame.translated(-geometry().topLeft()));
    });
    connect(m_geometryAnimation, &QVariantAnimation::finished, this, [this]() {
        const bool wasTransitioning = m_view->isTransitioning();
        m_view->finishTransition();
        if (wasTransitioning || m_previewFrame != m_targetFrame)
            setPreviewFrame(m_targetFrame);
    });

    m_hideTimer = new QTimer(this);
    m_hideTimer->setSingleShot(true);
    m_hideTimer->setInterval(500);

    m_layoutTimer = new QTimer(this);
    m_layoutTimer->setSingleShot(true);
    m_layoutTimer->setInterval(0);
    connect(m_layoutTimer, &QTimer::timeout, this, [this]() {
        // updateSize() hides the container when no windows are left.
        if (m_sourceModel)
            updateSize(m_sourceModel->rowCount());
    });

    m_previewDelayTimer = new QTimer(this);
    m_previewDelayTimer->setSingleShot(true);
    m_previewDelayTimer->setInterval(PREVIEW_WINDOW_DELAY);
    connect(m_previewDelayTimer, &QTimer::timeout, this, [this]() {
        if (m_pendingPreviewWinId == 0 || m_monitor.isNull())
            return;
        if (WM_HELPER->hasComposite())
            m_monitor->previewWindow(m_pendingPreviewWinId);
    });

    setWindowFlags(Qt::ToolTip | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus | Qt::FramelessWindowHint);
    setMouseTracking(true);
    initUI();

    connect(m_hideTimer, &QTimer::timeout, this, &X11WindowPreviewContainer::callHide);

    // showAppWindowList 变更时立即切换文字列表/缩略图展示，无需重新悬停。
    connect(TaskManagerSettings::instance(), &TaskManagerSettings::showAppWindowListChanged, this, [this]() {
        updateOrientation();
        m_view->doItemsLayout();
        updateSize();
        m_view->viewport()->update();
    });

    connect(m_closeAllButton, &DIconButton::clicked, this, [this]() {
        qCDebug(x11WindowPreview) << "closeAllButton clicked";
        if (!m_sourceModel) {
            return;
        }

        QList<uint32_t> windowIds;
        for (int i = 0; i < m_sourceModel->rowCount(); i++) {
            QModelIndex index = m_sourceModel->index(i, 0);
            uint32_t winId = index.data(TaskManager::WinIdRole).toUInt();
            if (winId != 0) {
                windowIds.append(winId);
            }
        }

        for (auto windowId : windowIds) {
            removeCachedPreview(windowId);
            X11Utils::instance()->closeWindow(windowId);
        }

        hide();
    });

    connect(m_view, &QListView::entered, this, [this](const QModelIndex &enter) {
        m_closeAllButton->setVisible(false);
        // 延迟预览：记录待预览窗口并重启定时器，300ms 后仍停留才显示窗口
        m_pendingPreviewWinId = enter.data(TaskManager::WinIdRole).toUInt();
        m_previewDelayTimer->start();

        // 获取图标，优先使用窗口图标，如果为空则使用应用图标
        QVariant iconData = enter.data(TaskManager::WinIconRole);
        if (iconData.toString().isEmpty()) {
            iconData = enter.data(TaskManager::IconNameRole);
        }
        updatePreviewIconFromString(iconData.toString());
        updatePreviewTitle(enter.data(TaskManager::WinTitleRole).toString());
    });
}

void X11WindowPreviewContainer::showPreviewWithModel(QAbstractItemModel *sourceModel,
                                                     const QPointer<QWindow> &window,
                                                     int32_t previewXoffset,
                                                     int32_t previewYoffset,
                                                     uint32_t direction)
{
    m_baseWindow = window;
    m_previewXoffset = previewXoffset;
    m_previewYoffset = previewYoffset;
    m_direction = direction;

    m_isDockPreviewCount += 1;

    // 只在第一次设置模型或模型真的发生变化时才重新设置
    if (m_sourceModel != sourceModel) {
        // 断开之前模型的连接
        if (m_sourceModel) {
            disconnect(m_sourceModel, nullptr, this, nullptr);
        }

        m_sourceModel = sourceModel;

        // 设置新模型给 view
        m_view->setModel(sourceModel);

        // 建立模型变化监听（只在模型真正变化时建立）
        if (sourceModel) {
            // 延迟到事件循环，确保视图完全更新后再计算大小；同一轮中的多个
            // 模型变化合并为一次布局，避免重复计算尺寸和重启动画。
            auto refreshLayout = [this]() { m_layoutTimer->start(); };

            connect(sourceModel, &QAbstractItemModel::rowsAboutToBeRemoved, this,
                    [this](const QModelIndex &, int first, int last) {
                if (!m_sourceModel)
                    return;
                for (int row = first; row <= last; ++row) {
                    const auto index = m_sourceModel->index(row, 0);
                    if (!index.isValid())
                        continue;
                    const uint32_t winId = index.data(TaskManager::WinIdRole).toUInt();
                    if (winId != 0)
                        removeCachedPreview(winId);
                }
            });

            connect(sourceModel, &QAbstractItemModel::rowsRemoved, this, refreshLayout);
            connect(sourceModel, &QAbstractItemModel::rowsInserted, this, refreshLayout);
            connect(sourceModel, &QAbstractItemModel::rowsMoved, this, refreshLayout);
            connect(sourceModel, &QAbstractItemModel::layoutChanged, this, refreshLayout);
        }
    }

    if (sourceModel && sourceModel->rowCount() > 0) {
        const QModelIndex &firstIndex = sourceModel->index(0, 0);
        // 获取图标，优先使用窗口图标，如果为空则使用应用图标
        QVariant iconData = firstIndex.data(TaskManager::WinIconRole);
        if (iconData.toString().isEmpty()) {
            iconData = firstIndex.data(TaskManager::IconNameRole);
        }
        updatePreviewIconFromString(iconData.toString());
        updatePreviewTitle(firstIndex.data(TaskManager::WinTitleRole).toString());
        updateSize(sourceModel->rowCount());
    } else {
        updateSize(0);
    }

    if (isHidden()) {
        show();
    }
}

void X11WindowPreviewContainer::updateOrientation()
{

    if (m_direction % 2 == 0 && !TaskManagerSettings::instance()->showAppWindowList()
        && WM_HELPER->hasComposite() && WM_HELPER->hasBlurWindow()) {
        m_view->setFlow(QListView::LeftToRight);
    } else {
        m_view->setFlow(QListView::TopToBottom);
    }

    updateSize();
}

void X11WindowPreviewContainer::callHide()
{
    if (m_isPreviewEntered) return;
    if (m_isDockPreviewCount > 0) return;

    hide();
    clearPreviewCaches();
}

void X11WindowPreviewContainer::hidePreView()
{
    m_isDockPreviewCount -= 1;
    m_isDockPreviewCount = std::max(0, m_isDockPreviewCount);
    m_hideTimer->start();
}

void X11WindowPreviewContainer::enterEvent(QEnterEvent* event)
{
    m_isPreviewEntered = true;
    // Hand input back to the live view before a thumbnail can be clicked.
    if (m_view->isTransitioning())
        m_geometryAnimation->setCurrentTime(m_geometryAnimation->duration());
    return DBlurEffectWidget::enterEvent(event);
}

void X11WindowPreviewContainer::leaveEvent(QEvent* event)
{
    m_isPreviewEntered = false;
    m_hideTimer->start();
    m_closeAllButton->setVisible(false);
    return DBlurEffectWidget::leaveEvent(event);
}

void X11WindowPreviewContainer::showEvent(QShowEvent *event)
{
    updateOrientation();
    m_closeAllButton->setVisible(false);
    return DBlurEffectWidget::showEvent(event);
}

void X11WindowPreviewContainer::hideEvent(QHideEvent*)
{
    m_geometryAnimation->stop();
    m_view->clearThumbnails();
    m_isPreviewEntered = false;
    // 隐藏可能不经过 hidePreView()（例如最后一个窗口关闭）。
    m_isDockPreviewCount = 0;
    m_previewDelayTimer->stop();
    m_pendingPreviewWinId = 0;
    // Every hide path (click, last window closed, hide timer) ends here, so
    // release the cached captures and icons here rather than only in callHide().
    clearPreviewCaches();

    // 只通知监视器清空预览状态，让 TaskManager 统一管理模型清理
    // 不要在这里断开模型连接，因为 clearPreviewState 信号会触发 TaskManager 的 clearFilter
    // QPointer 会自动处理对象销毁的情况
    if (m_monitor) {
        m_monitor->clearPreviewState();
    }
}

qreal X11WindowPreviewContainer::previewDevicePixelRatio() const
{
    // The preview is sized before it moves to the dock's screen, so its own
    // ratio may still be that of another screen.
    return m_baseWindow ? m_baseWindow->devicePixelRatio() : devicePixelRatioF();
}

void X11WindowPreviewContainer::updatePosition()
{
    if (!m_baseWindow || !m_baseWindow->screen() || !m_targetSize.isValid())
        return;

    auto screenRect = m_baseWindow->screen()->geometry();
    auto dockWindowPosition = m_baseWindow->position();
    int xPosition = dockWindowPosition.x() + m_previewXoffset;
    int yPosition = dockWindowPosition.y() + m_previewYoffset;
    const int width = m_targetSize.width();
    const int height = m_targetSize.height();
    switch(m_direction) {
        case 0: {
            xPosition -= width / 2;
            break;
        }
        case 1: {
            xPosition -= width;
            yPosition -= height / 2;
            break;
        }
        case 2: {
            xPosition -= width / 2;
            yPosition -= height;
            break;
        }
        case 3: {
            yPosition -= height / 2;
            break;
        }
        default: {
            qCWarning(x11WindowPreview) << QStringLiteral("unknown dock direction");
            break;
        }
    }

    xPosition = std::max(xPosition, screenRect.x() + 10);
    xPosition = std::min(xPosition, screenRect.x() + screenRect.width() - width - 10);

    yPosition = std::max(yPosition, screenRect.y() + 10);
    yPosition = std::min(yPosition, screenRect.y() + screenRect.height() - height - 10);

    const QRect target(QPoint(xPosition, yPosition), m_targetSize);
    auto *connection = X11Utils::instance()->getXcbConnection();
    const auto *shape = connection ? xcb_get_extension_data(connection, &xcb_shape_id) : nullptr;
    const bool fixedSurface = shape && shape->present && WM_HELPER->hasComposite() && WM_HELPER->hasBlurWindow();
    const bool wasFixedSurface = m_useFixedSurface;
    setUseFixedSurface(fixedSurface);
    if (!fixedSurface) {
        m_geometryAnimation->stop();
        m_view->clearThumbnails();
        setGeometry(target);
        setPreviewFrame(target);
        return;
    }

    auto thumbnails = TaskManagerSettings::instance()->showAppWindowList()
        ? QList<PreviewsListView::Thumbnail>() : m_view->thumbnails(previewDevicePixelRatio());
    const bool moveThumbnails = !m_isPreviewEntered && m_view->shouldMoveThumbnails(thumbnails);
    // Only the animated strip can draw inside a frame smaller than its layout.
    const QSize startSize = moveThumbnails ? m_previewFrame.size() : m_previewFrame.size().expandedTo(m_targetSize);
    const QSize delta = m_previewFrame.size() - startSize;
    const int dx = m_direction % 2 == 0 ? delta.width() / 2 : (m_direction == 1 ? delta.width() : 0);
    const int dy = m_direction % 2 != 0 ? delta.height() / 2 : (m_direction == 2 ? delta.height() : 0);
    const QRect start(m_previewFrame.topLeft() + QPoint(dx, dy), startSize);
    const bool exposed = isVisible() && windowHandle()->isExposed();
    const bool animate = wasFixedSurface && exposed
        && screenRect.contains(start) && (start != target || moveThumbnails);

    if (animate && m_geometryAnimation->state() == QAbstractAnimation::Running
        && m_targetFrame == target && m_view->matches(thumbnails))
        return;

    const qreal progress = m_geometryAnimation->currentValue().toReal();
    m_geometryAnimation->stop();
    m_view->setThumbnails(std::move(thumbnails), animate && moveThumbnails, progress, m_previewFrame.size());
    // Keep one X11 backing store while the visible frame changes. KWin can
    // briefly crop the previous pixmap if the native window is resized per frame.
    const int shadow = PREVIEW_SHADOW_RADIUS + PREVIEW_SHADOW_OFFSET;
    const QRect bounds = (animate ? start.united(target) : target).adjusted(-shadow, -shadow, shadow, shadow);
    const QRect surface = m_direction % 2 == 0
        ? QRect(screenRect.x(), bounds.y(), screenRect.width(), bounds.height())
        : QRect(bounds.x(), screenRect.y(), bounds.width(), screenRect.height());
    if (!exposed || !geometry().contains(surface))
        setGeometry(surface);

    if (!animate) {
        setPreviewFrame(target);
        return;
    }
    m_startFrame = start;
    m_targetFrame = target;
    setPreviewFrame(start);
    m_geometryAnimation->start();
}

void X11WindowPreviewContainer::setPreviewFrame(const QRect &frame)
{
    m_previewFrame = frame;
    const QRect visible = frame.translated(-geometry().topLeft());
    const bool transitioning = m_view->isTransitioning();
    m_contentWidget->move(transitioning ? visible.topLeft() : visible.center() - m_contentWidget->rect().center());
    const QRect clipRect(QPoint(), visible.size());
    if (transitioning && !clipRect.contains(m_contentWidget->rect()))
        m_contentWidget->setMask(QRegion(clipRect));
    else if (!m_contentWidget->mask().isEmpty())
        m_contentWidget->clearMask();

    if (m_useFixedSurface) {
        const int radius = DGuiApplicationHelper::instance()->applicationTheme()->windowRadius(PREVIEW_SHADOW_RADIUS);
        QPainterPath clip;
        clip.addRoundedRect(visible, radius, radius);
        setMaskPath(clip);
        DPlatformHandle::setWindowBlurAreaByWM(windowHandle(), QList<QPainterPath>{clip});

        const qreal dpr = windowHandle()->devicePixelRatio();
        const xcb_rectangle_t input{qint16(qRound(visible.x() * dpr)), qint16(qRound(visible.y() * dpr)),
                                    quint16(qRound(visible.width() * dpr)), quint16(qRound(visible.height() * dpr))};
        auto *connection = X11Utils::instance()->getXcbConnection();
        xcb_shape_rectangles(connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT,
                             XCB_CLIP_ORDERING_UNSORTED, winId(), 0, 0, 1, &input);
        xcb_flush(connection);
    }
    // The fixed surface spans the whole screen edge; repaint only what the
    // frame covered before and covers now instead of the entire window.
    update(m_paintedFrame.united(visible));
    m_paintedFrame = visible;
}

void X11WindowPreviewContainer::setUseFixedSurface(bool enabled)
{
    if (m_useFixedSurface == enabled)
        return;

    m_useFixedSurface = enabled;
    DPlatformHandle handle(windowHandle());
    const int radius = DGuiApplicationHelper::instance()->applicationTheme()->windowRadius(PREVIEW_SHADOW_RADIUS);
    handle.setWindowRadius(enabled ? 0 : radius);
    handle.setShadowColor(QColor(0, 0, 0, enabled ? 0 : 153));
    handle.setBorderWidth(enabled ? 0 : 1);
    handle.setEnableBlurWindow(!enabled && WM_HELPER->hasBlurWindow());
    if (!enabled) {
        auto *connection = X11Utils::instance()->getXcbConnection();
        xcb_shape_mask(connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, winId(), 0, 0, XCB_NONE);
        xcb_flush(connection);
        setMaskPath(QPainterPath());
    }
}

void X11WindowPreviewContainer::paintEvent(QPaintEvent *event)
{
    const QRect frame = m_previewFrame.translated(-geometry().topLeft());
    DBlurEffectWidget::paintEvent(event);
    if (m_view->isTransitioning()) {
        QPainter painter(this);
        m_view->paintTransition(&painter, frame, m_geometryAnimation->currentValue().toReal());
    }
}

void X11WindowPreviewContainer::updatePreviewTitle(const QString& title)
{
    m_previewTitleStr = title;
    m_previewTitle->setText(m_previewTitleStr);
}

void X11WindowPreviewContainer::initUI()
{
    m_view = new PreviewsListView(m_contentWidget);
    m_view->setObjectName("windowpreviewlist");
    QVBoxLayout* mainLayout = new QVBoxLayout;
    QHBoxLayout* titleLayout = new QHBoxLayout;
    titleLayout->setContentsMargins(5, 0, 5, 0);
    titleLayout->setSpacing(0);

    m_previewIcon = new QLabel(this);
    m_previewTitle = new DLabel(this);
    m_previewTitle->setFixedHeight(PREVIEW_TITLE_HEIGHT);
    m_previewIcon->setFixedSize(PREVIEW_TITLE_HEIGHT, PREVIEW_TITLE_HEIGHT);
    m_previewIcon->setScaledContents(true);

    m_closeAllButton = new DIconButton(this);
    m_closeAllButton->setObjectName("CloseAllButton");

    m_closeAllButton->setIconSize(QSize(16, 16));
    m_closeAllButton->setIcon(DDciIcon::fromTheme("close"));
    m_closeAllButton->setFixedSize(PREVIEW_TITLE_HEIGHT, PREVIEW_TITLE_HEIGHT);
    m_closeAllButton->setEnabledCircle(true);

    DIconButtonHoverFilter *hoverHandler = new DIconButtonHoverFilter(this);
    m_closeAllButton->installEventFilter(hoverHandler);

    m_previewIcon->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_previewTitle->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_previewTitle->setElideMode(Qt::ElideRight);

    auto updateWindowTitleColorType = [this](){
        QPalette pa = palette();
        auto type = DGuiApplicationHelper::instance()->themeType();
        pa.setColor(QPalette::WindowText, type == DGuiApplicationHelper::ColorType::LightType ? Qt::black : Qt::white);
        m_previewTitle->setPalette(pa);
    };

    updateWindowTitleColorType();

    connect(DGuiApplicationHelper::instance(), & DGuiApplicationHelper::themeTypeChanged, this , updateWindowTitleColorType);

    titleLayout->addWidget(m_previewIcon);
    titleLayout->setSpacing(0);
    titleLayout->setContentsMargins(QMargins(PREVIEW_HOVER_BORDER, 0, PREVIEW_HOVER_BORDER, 0));
    titleLayout->addSpacing(6);
    titleLayout->addWidget(m_previewTitle);
    titleLayout->addStretch();
    titleLayout->addWidget(m_closeAllButton, 0, Qt::AlignRight);

    // 模型将在 showPreviewWithModel 中设置
    m_view->setItemDelegate(new AppItemWindowDeletegate(m_view, this));
    m_view->setMouseTracking(true);
    m_view->viewport()->installEventFilter(this);
    m_view->setAutoFillBackground(false);
    m_view->setFrameStyle(QFrame::NoFrame);
    m_view->setSpacing(2);
    m_view->setVerticalScrollBarPolicy(Qt::ScrollBarPolicy::ScrollBarAlwaysOff);
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarPolicy::ScrollBarAlwaysOff);
    m_view->setSizeAdjustPolicy(QAbstractScrollArea::AdjustToContents);
    auto policy = m_view->sizePolicy();
    policy.setRetainSizeWhenHidden(true);
    m_view->setSizePolicy(policy);

    QPalette pal = m_view->palette();
    pal.setColor(QPalette::Base, Qt::transparent);
    m_view->setPalette(pal);

    m_titleWidget->setLayout(titleLayout);

    mainLayout->addWidget(m_titleWidget, 0, Qt::AlignHCenter);
    mainLayout->addSpacing(PREVIEW_TITLE_BOTTOMMARGIN - PREVIEW_HOVER_BORDER - m_view->spacing());
    mainLayout->addWidget(m_view);
    mainLayout->setAlignment(m_view, Qt::AlignCenter);
    mainLayout->setSpacing(0);
    mainLayout->setContentsMargins(PREVIEW_CONTENT_MARGIN - PREVIEW_HOVER_BORDER, PREVIEW_CONTENT_MARGIN - PREVIEW_HOVER_BORDER / 2,
                                    PREVIEW_CONTENT_MARGIN - PREVIEW_HOVER_BORDER, PREVIEW_CONTENT_MARGIN - PREVIEW_HOVER_BORDER);

    m_contentWidget->setLayout(mainLayout);

    setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::MinimumExpanding);
    winId();
    if (auto handle = this->windowHandle()) {
        handle->setProperty("isDockPreview", true);
    }
    DPlatformHandle handler(this->windowHandle());
    handler.setShadowRadius(PREVIEW_SHADOW_RADIUS * qApp->devicePixelRatio());
    handler.setShadowColor(QColor(0, 0, 0, 0.6 * 255));
    handler.setShadowOffset(QPoint(0, PREVIEW_SHADOW_OFFSET * qApp->devicePixelRatio()));
}

void X11WindowPreviewContainer::updateSize(int windowCount)
{
    if (windowCount != -1) {
        if (windowCount == 0) {
            DBlurEffectWidget::hide();
            return;
        }
    }

    m_view->adjustSize();
    m_view->updateGeometry();

    const QSize screenSize = screen()->size();
    // viewportSizeHint() walks every row (and its delegate sizeHint), so compute it once.
    const QSize listSize = m_view->viewportSizeHint();

    // ListView的高度 + Title下边距 + Container上下边距
    const bool beyondHeight = listSize.height() + 2 * PREVIEW_CONTENT_MARGIN + PREVIEW_TITLE_HEIGHT > screenSize.height();
    const int listviewContainerHeight = listSize.height() + PREVIEW_TITLE_BOTTOMMARGIN - PREVIEW_HOVER_BORDER
        + 2 * (PREVIEW_CONTENT_MARGIN - PREVIEW_HOVER_BORDER) + PREVIEW_TITLE_HEIGHT;
    int height = listviewContainerHeight;
    if (beyondHeight) {
        // 2D模式下Listview纵向排列, 需要去掉任务栏高度, 所以减去 m_baseWindow->height()
        height = screenSize.height() - 2 * PREVIEW_CONTENT_MARGIN;
        if (m_direction % 2 == 0)
            height -= m_baseWindow->height();
    }

    const bool beyondWidth = listSize.width() + 2 * (PREVIEW_CONTENT_MARGIN + PREVIEW_CONTAINER_MARGIN) > screenSize.width();
    int width = listSize.width() + 2 * (PREVIEW_CONTENT_MARGIN - PREVIEW_HOVER_BORDER);
    if (m_direction % 2 == 0 && beyondWidth)
        width = screenSize.width() - 2 * PREVIEW_CONTENT_MARGIN;

    m_targetSize = QSize(width, height);
    m_titleWidget->setFixedWidth(m_view->width());
    if (m_targetSize.width() < PREVIEW_MINI_WIDTH && m_view->width() + m_contentWidget->contentsMargins().left() * 2 <= PREVIEW_MINI_WIDTH)
        m_targetSize.setWidth(qBound(m_targetSize.width(), m_contentWidget->sizeHint().width(), PREVIEW_MINI_WIDTH));
    m_contentWidget->setFixedSize(m_targetSize);
    m_contentWidget->layout()->activate();
    m_view->doItemsLayout();
    updatePosition();
}

bool X11WindowPreviewContainer::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_view->viewport()) return false;

    switch (event->type()) {
    case QEvent::HoverLeave: {
        // 取消尚未触发的延迟预览
        m_previewDelayTimer->stop();
        m_pendingPreviewWinId = 0;
        if (WM_HELPER->hasComposite()) {
            m_monitor->cancelPreviewWindow();
        }

        m_closeAllButton->setVisible(true);
        if (!m_sourceModel || m_sourceModel->rowCount() == 0)
            return false;
        updatePreviewTitle(m_previewTitleStr);
        break;
    }
    case QEvent::QEvent::MouseButtonRelease: {
        auto mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() != Qt::LeftButton) return false;

        // cancel preview b4 active window
        m_previewDelayTimer->stop();
        m_pendingPreviewWinId = 0;
        if (WM_HELPER->hasComposite())
            m_monitor->cancelPreviewWindow();

        auto index = m_view->indexAt(mouseEvent->pos());
        if (index.isValid()) {
            X11Utils::instance()->setActiveWindow(index.data(TaskManager::WinIdRole).toUInt());
        }
        DBlurEffectWidget::hide();
        break;
    }
    default: {}
    }

    return false;
}

void X11WindowPreviewContainer::updatePreviewIconFromString(const QString &stringData)
{
    QPixmap pix;
    const QStringList strs = stringData.split("base64,");
    if (strs.size() == 2) {
        // is base64 image data
        pix.loadFromData(QByteArray::fromBase64(strs.at(1).toLatin1()));
    } else {
        // is (likely) icon name from theme
        const int scaledSize = PREVIEW_TITLE_HEIGHT * qApp->devicePixelRatio();
        pix = QIcon::fromTheme(stringData).pixmap(scaledSize, scaledSize);
    }

    if (pix.isNull()) {
        qCInfo(x11WindowPreview) << "Cannot load icon from string data:" << stringData;
        pix = QPixmap(PREVIEW_TITLE_HEIGHT, PREVIEW_TITLE_HEIGHT);
        pix.fill(Qt::transparent);
    }

    m_previewIcon->setPixmap(pix);
}
}
