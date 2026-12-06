#include "DocumentIO.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <utility>

namespace mdedit {
namespace {

    bool writeCopy(const QUrl& url, QByteArrayView bytes, QString& error)
    {
        error.clear();
        if (!url.isLocalFile()) {
            error = QCoreApplication::translate("DocumentIO", "Choose a local destination.");
            return false;
        }

        QSaveFile file(url.toLocalFile());
        if (!file.open(QIODevice::WriteOnly)
            || file.write(bytes.data(), bytes.size()) != bytes.size() || !file.commit()) {
            error = file.errorString();
            return false;
        }
        return true;
    }

} // namespace

QString normalizeLineEndings(QString text)
{
    text.replace(QLatin1StringView("\r\n"), QLatin1StringView("\n"));
    text.replace(u'\r', u'\n');
    return text;
}

std::optional<MarkdownFile> MarkdownFile::open(const QUrl& url, QString& error)
{
    error.clear();
    if (!url.isLocalFile()) {
        error = QCoreApplication::translate("DocumentIO", "Choose a local file.");
        return std::nullopt;
    }

    QFile file(url.toLocalFile());
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return std::nullopt;
    }
    auto bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        error = file.errorString();
        return std::nullopt;
    }

    MarkdownFile result;
    result.m_name = QFileInfo(file.fileName()).fileName();
    result.m_source = QString::fromUtf8(bytes);
    result.m_originalBytes = std::move(bytes);
    return result;
}

bool MarkdownFile::saveCopy(const QUrl& url, QString& error) const
{
    return writeCopy(url, m_originalBytes, error);
}

bool MarkdownFile::saveCopy(const QUrl& url, QStringView editedText, QString& error) const
{
    return writeCopy(url, encode(editedText), error);
}

std::optional<MarkdownFile> MarkdownFile::saveAs(
    const QUrl& url, std::optional<QStringView> editedText, QString& error) const
{
    auto bytes = editedText ? encode(*editedText) : m_originalBytes;
    if (!writeCopy(url, bytes, error)) {
        return std::nullopt;
    }

    MarkdownFile result;
    result.m_name = QFileInfo(url.toLocalFile()).fileName();
    result.m_source = QString::fromUtf8(bytes);
    result.m_originalBytes = std::move(bytes);
    return result;
}

bool MarkdownFile::matchesOnDisk(const QUrl& url) const
{
    QFile file(url.toLocalFile());
    return file.open(QIODevice::ReadOnly) && file.size() == m_originalBytes.size()
        && file.readAll() == m_originalBytes && file.error() == QFileDevice::NoError;
}

QByteArray MarkdownFile::encode(QStringView text) const
{
    const auto firstCr = m_originalBytes.indexOf('\r');
    const auto firstLf = m_originalBytes.indexOf('\n');
    auto bytes = text.toUtf8();
    if (firstCr >= 0 && (firstLf < 0 || firstCr < firstLf)) {
        const auto crlf = firstLf == firstCr + 1;
        bytes.replace("\n", crlf ? "\r\n" : "\r");
    }
    if (m_originalBytes.startsWith("\xef\xbb\xbf")) {
        bytes.prepend("\xef\xbb\xbf");
    }
    return bytes;
}

} // namespace mdedit
