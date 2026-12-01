// Test-only plugin for test_c4_privacy: like c4_probe_plugin, but its
// metadata has no "name", so its file-derived id ("libc4_trap_plugin")
// differs from its runtime name() ("C4Trap") (gate round 1, M1).
#include "core/plugininterface.h"

#include <QFile>
#include <QObject>

namespace {

void mark(const char *line)
{
    QFile file(QString::fromLocal8Bit(qgetenv("C4_PROBE_MARKER")));
    if (!file.fileName().isEmpty() && file.open(QIODevice::Append))
        file.write(line);
}

} // namespace

class C4TrapPlugin : public QObject, public PluginInterface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PluginInterface_iid)
    Q_INTERFACES(PluginInterface)

public:
    C4TrapPlugin() { mark("constructed\n"); }

    QString name() const override { return QStringLiteral("C4Trap"); }
    QString version() const override { return QStringLiteral("1.0"); }
    QString description() const override { return QStringLiteral("No metadata name"); }
    QString author() const override { return QStringLiteral("PrimeEdit tests"); }

    bool initialize(EditorAPI *) override
    {
        mark("initialized\n");
        return true;
    }
    void shutdown() override {}
};

#include "c4_trap_plugin.moc"
