// Driver for the P1.11 strace receipt (spec
// docs/superpowers/specs/2026-11-27-pr5-review-data-safety.md, section 5;
// re-run for SB1, spec 2026-11-28-scintilla-migration.md 5.6): a direct write
// (the target has a second hard link) of text larger than the original, under
// RLIMIT_FSIZE so the write cannot complete. Either way the file must keep its
// original bytes; exit 0 when it does and the save returned IoError.
//
//   cmake --build <build> --target p111_direct_write_driver
//   D=<build>/tests/regression/p111_direct_write_driver
//   W=tests/regression/tools/scratch_env.sh
//   # plain: fallocate fails EFBIG -> IoError, Unchanged
//   $W <scratch> strace -f -e trace=fallocate,pwrite64,ftruncate $D <scratch>/work
//   # injected: unreserved write fails past the limit -> IoError, Restored
//   $W <scratch> strace -f -e trace=fallocate,pwrite64,ftruncate,fsync \
//       -e inject=fallocate:error=EOPNOTSUPP $D <scratch>/work
//
// Not built by default and not a CTest.
#include "test_isolation.h"

#include "core/document.h"

#include <QApplication>
#include <QFile>

#include <csignal>
#include <cstdio>
#include <sys/resource.h>
#include <unistd.h>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    isolateFromUserData();
    if (argc != 2) {
        std::fprintf(stderr, "usage: p111_direct_write_driver <scratch-dir>\n");
        return 2;
    }
    const QString dir = QString::fromLocal8Bit(argv[1]);
    const QString target = dir + "/target.txt";
    const QString link = dir + "/link.txt";
    QFile::remove(target);
    QFile::remove(link);
    const QByteArray original(4096, 'o');
    {
        QFile f(target);
        if (!f.open(QIODevice::WriteOnly) || f.write(original) != original.size())
            return 2;
    }
    if (::link(QFile::encodeName(target).constData(), QFile::encodeName(link).constData()) != 0)
        return 2;

    Document doc;
    if (!doc.load(target))
        return 2;
    doc.setText(QString(64 * 1024, QLatin1Char('n')));
    std::signal(SIGXFSZ, SIG_IGN);
    const rlimit limit{8192, 8192};
    setrlimit(RLIMIT_FSIZE, &limit);
    const SaveResult result = doc.save();

    QFile check(target);
    const bool identical = check.open(QIODevice::ReadOnly) && check.readAll() == original;
    std::printf("save result=%d (IoError=%d) diskState=%d (Unchanged=0 Restored=1 Damaged=2) "
                "lastError=[%s] bytesIdentical=%d\n",
                int(result), int(SaveResult::IoError), int(doc.lastSaveDiskState()),
                qPrintable(doc.lastError()), identical ? 1 : 0);
    return result == SaveResult::IoError && identical ? 0 : 1;
}
