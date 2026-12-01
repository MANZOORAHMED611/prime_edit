// Test-only plugin for test_c4_privacy. It appends a line to the file named
// by $C4_PROBE_MARKER whenever its code runs, so a test can prove that a
// disabled plugin's code never ran and that a plugin is initialised once.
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

class C4ProbePlugin : public QObject, public PluginInterface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PluginInterface_iid FILE "c4_probe_plugin.json")
    Q_INTERFACES(PluginInterface)

public:
    C4ProbePlugin() { mark("constructed\n"); }

    QString name() const override { return QStringLiteral("C4Probe"); }
    QString version() const override { return QStringLiteral("1.0"); }
    QString description() const override { return QStringLiteral("Records when its code runs"); }
    QString author() const override { return QStringLiteral("PrimeEdit tests"); }

    bool initialize(EditorAPI *) override
    {
        mark("initialized\n");
        return true;
    }
    void shutdown() override {}
};

#include "c4_probe_plugin.moc"
