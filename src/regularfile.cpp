#include "regularfile.h"

#include <QFileInfo>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

RegularFile::Status fail(QString *error, int code) {
    if (error)
        *error = QString::fromLocal8Bit(std::strerror(code));
    return RegularFile::Status::Failed;
}

} // namespace

RegularFile::Status RegularFile::open(const QString &path, QFile &file, QString *error) {
    // Checked before opening as well, so a device is never even opened:
    // opening some has effects of its own.
    const QFileInfo info(path);
    if (!info.exists())
        return Status::Missing;
    if (!info.isFile())
        return Status::NotAFile;

    const int descriptor = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (descriptor < 0)
        return errno == ENOENT || errno == ENOTDIR ? Status::Missing : fail(error, errno);
    struct stat status {};
    if (::fstat(descriptor, &status) != 0) {
        const int code = errno;
        ::close(descriptor);
        return fail(error, code);
    }
    if (!S_ISREG(status.st_mode)) {
        ::close(descriptor);
        return Status::NotAFile;
    }
    if (!file.open(descriptor, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        if (error)
            *error = file.errorString();
        ::close(descriptor);
        return Status::Failed;
    }
    return Status::Opened;
}
