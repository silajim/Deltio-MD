#include "ImagePreviewLoader.h"

#include <QImageReader>

#include <utility>

namespace mdedit {

ImagePreviewLoader::ImagePreviewLoader() { m_pool.setMaxThreadCount(2); }

ImagePreviewLoader::~ImagePreviewLoader()
{
    m_pool.clear();
    m_pool.waitForDone();
}

void ImagePreviewLoader::setDocument(const QUrl& url)
{
    ++m_generation;
    m_pool.clear();
    m_requested.clear();
    m_document = url;
}

void ImagePreviewLoader::request(const QString& source)
{
    if (m_requested.contains(source)) {
        return;
    }
    m_requested.insert(source);
    const auto url = QUrl::fromEncoded(source.toUtf8());
    if (url.isRelative() && !m_document.isLocalFile()) {
        return;
    }
    const auto local = m_document.resolved(url);
    if (!local.isLocalFile() || !local.authority().isEmpty()) {
        return;
    }
    const auto path = local.toLocalFile();
    if (path.isEmpty() || path.startsWith(QLatin1StringView("//"))
        || path.startsWith(QLatin1StringView("\\\\"))) {
        return;
    }

    const auto generation = m_generation;
    m_pool.start([this, path, source, generation] {
        constexpr int maxSide = 1600;
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const auto size = reader.size();
        if (qMax(size.width(), size.height()) > maxSide) {
            reader.setScaledSize(size.scaled(maxSide, maxSide, Qt::KeepAspectRatio));
        }
        auto image = reader.read();
        if (qMax(image.width(), image.height()) > maxSide) {
            image = image.scaled(maxSide, maxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        QMetaObject::invokeMethod(
            this,
            [this, source, generation, image = std::move(image)] {
                if (generation == m_generation) {
                    emit ready(source, image);
                }
            },
            Qt::QueuedConnection);
    });
}

} // namespace mdedit
