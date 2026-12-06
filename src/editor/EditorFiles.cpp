#include "MarkdownEditor.h"

#include "MarkdownParser.h"

#include <QDir>
#include <QFileInfo>

#include <utility>

namespace {

QUrl absoluteFileUrl(const QUrl& url)
{
    return url.isLocalFile() ? QUrl::fromLocalFile(QFileInfo(url.toLocalFile()).absoluteFilePath())
                             : url;
}

} // namespace

void MarkdownEditor::newFile() { resetFile(std::nullopt, { }); }

QString MarkdownEditor::localFilePath(const QUrl& url) const
{
    return QDir::toNativeSeparators(url.toLocalFile());
}

QString MarkdownEditor::openFile(const QUrl& url)
{
    const auto target = absoluteFileUrl(url);
    QString error;
    if (auto file = mdedit::MarkdownFile::open(target, error)) {
        resetFile(std::move(file), target);
    }
    return error;
}

void MarkdownEditor::resetFile(std::optional<mdedit::MarkdownFile> file, const QUrl& url)
{
    m_typingTimer.invalidate();
    m_preedit = { };
    clearPendingStyles();
    m_caretEngaged = false;
    m_displayDirty = true;
    m_verticalX.reset();
    m_file = std::move(file);
    m_fileUrl = url;
    m_document.setUndoRedoEnabled(false);
    m_document.setPlainText(m_file ? mdedit::normalizeLineEndings(m_file->source()) : QString());
    m_document.setUndoRedoEnabled(true);
    m_document.setModified(false);
    m_cursor = QTextCursor(&m_document);
    m_originalText = documentText();
    m_imageLoader.setDocument(url);
    m_layout.clearImages();
    setChangedOnDisk(false);
    watchFile();
    if (m_file) {
        checkDisk();
    }
    syncPendingParse();
    refreshPosition(false);
    setContentY(0);
    emit documentChanged();
}

QString MarkdownEditor::saveFile()
{
    return m_file ? saveFileAs(m_fileUrl) : tr("Choose a destination for this document.");
}

QString MarkdownEditor::saveFileAs(const QUrl& url)
{
    finishComposition();
    m_typingTimer.invalidate();
    const auto target = absoluteFileUrl(url);
    if (m_file && target.isLocalFile()
        && QFileInfo(target.toLocalFile()) == QFileInfo(m_fileUrl.toLocalFile())) {
        checkDisk();
        if (changedOnDisk()) {
            return tr("The file changed on disk. Save As to a different file or reload the disk "
                      "version.");
        }
    }
    const auto text = documentText();
    const auto editedText
        = m_file && text == m_originalText ? std::nullopt : std::optional<QStringView>(text);
    const auto original = m_file.value_or(mdedit::MarkdownFile());
    QString error;
    auto saved = original.saveAs(target, editedText, error);
    if (!saved) {
        return error;
    }

    const bool newLocation = m_fileUrl != target;
    m_file = std::move(saved);
    m_fileUrl = target;
    m_originalText = text;
    m_document.setModified(false);
    if (newLocation) {
        m_imageLoader.setDocument(target);
        m_layout.clearImages();
        rebuildDisplay();
        setContentY(m_contentY);
    }
    watchFile();
    checkDisk();
    emit documentChanged();
    return { };
}

void MarkdownEditor::watchFile()
{
    m_fileChangeTimer.stop();
    const auto paths = m_fileWatcher.files() + m_fileWatcher.directories();
    if (!paths.isEmpty()) {
        m_fileWatcher.removePaths(paths);
    }
    if (m_fileUrl.isLocalFile()) {
        m_fileWatcher.addPath(QFileInfo(m_fileUrl.toLocalFile()).absolutePath());
    }
}

void MarkdownEditor::checkDisk()
{
    if (!m_file) {
        return;
    }
    const auto path = m_fileUrl.toLocalFile();
    if (!m_fileWatcher.files().contains(path) && QFileInfo::exists(path)) {
        m_fileWatcher.addPath(path);
    }
    setChangedOnDisk(!m_file->matchesOnDisk(m_fileUrl));
}

void MarkdownEditor::setChangedOnDisk(bool changed)
{
    if (m_changedOnDisk != changed) {
        m_changedOnDisk = changed;
        emit changedOnDiskChanged();
    }
}
