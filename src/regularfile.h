#pragma once

#include <QFile>
#include <QString>

// Opening a path the reader was handed, which may be anything: a FIFO blocks
// open() until someone writes to it, and a device like /dev/tty blocks the
// first read. Either would stall the one thread that loads documents, and
// with it quitting. Only a regular file is ever opened for reading.
namespace RegularFile {

enum class Status {
    Opened,
    Missing,
    // A folder, a FIFO, a socket or a device.
    NotAFile,
    Failed,
};

// Opens the path for reading into `file`, if it is a regular file. The open
// itself never blocks, and the type is checked on what was opened, so a
// path swapped for a FIFO in between is caught too. On Failed, `error`
// says why.
Status open(const QString &path, QFile &file, QString *error = nullptr);

}
