#pragma once

#include <QImage>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QUrl>

namespace mdedit {

class ImagePreviewLoader : public QObject {
    Q_OBJECT

public:
    ImagePreviewLoader();
    ~ImagePreviewLoader() override;

    void setDocument(const QUrl& url);
    void request(const QString& source);

signals:
    void ready(const QString& source, const QImage& image);

private:
    QUrl m_document;
    QSet<QString> m_requested;
    quint64 m_generation = 0;
    QThreadPool m_pool;
};

} // namespace mdedit
