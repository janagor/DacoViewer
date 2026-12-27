#ifndef DACOVIEWER_CONTROLLER_H
#define DACOVIEWER_CONTROLLER_H
#include "models.h"
#include <QTimer>
#include <QUrl>

namespace dacoviewer {
QString candidateSummary(const Candidate &candidate);
class Controller : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *structure READ structure CONSTANT)
    Q_PROPERTY(QAbstractItemModel *input READ input CONSTANT)
    Q_PROPERTY(QAbstractItemModel *output READ output CONSTANT)
    Q_PROPERTY(QStringList formatNames READ formatNames CONSTANT)
    Q_PROPERTY(bool canReplay READ canReplay NOTIFY changed)
    Q_PROPERTY(bool canInspect READ canInspect NOTIFY selected)
    Q_PROPERTY(QUrl thumbnail READ thumbnail NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString detail READ detail NOTIFY selected)
    Q_PROPERTY(QString selectedId READ selectedId NOTIFY selected)
    Q_PROPERTY(QStringList alternatives READ alternatives NOTIFY selected)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool browser READ browser CONSTANT)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QStringList experiments READ experiments NOTIFY changed)
    Q_PROPERTY(bool canCompare READ canCompare NOTIFY changed)
    Q_PROPERTY(int packetCount READ packetCount NOTIFY changed)
    Q_PROPERTY(int packetIndex READ packetIndex NOTIFY selected)
    Q_PROPERTY(QVariantMap wireStats READ wireStats NOTIFY changed)
    Q_PROPERTY(QVariantMap plainStats READ plainStats NOTIFY changed)
public:
    Controller();
    Q_PROPERTY(QVariantMap png READ png NOTIFY changed)
    Q_PROPERTY(QVariantMap imageInfo READ imageInfo NOTIFY changed)
    QVariantMap imageInfo() const;
    Q_INVOKABLE QVariantMap qoiLink(QString offset, int bit);
    Q_PROPERTY(QVariantMap point READ point NOTIFY pointChanged)
    Q_PROPERTY(QVariantMap sampleCursor READ sampleCursor NOTIFY cursorChanged)
    QVariantMap sampleCursor() const;
    Q_PROPERTY(QVariantMap breadcrumb READ breadcrumb NOTIFY cursorChanged)
    QVariantMap breadcrumb() const;
    Q_INVOKABLE void followPixel(int x, int y);
    Q_PROPERTY(QString hoverText READ hoverText NOTIFY hoverChanged)
    Q_PROPERTY(bool resolving READ resolving NOTIFY resolvingChanged)
    Q_PROPERTY(bool selectionPending READ selectionPending NOTIFY cursorChanged)
    QVariantMap png() const;
    QVariantMap point() const { return m_point; }
    QString hoverText() const { return m_hoverText; }
    bool resolving() const { return m_resolving; }
    bool selectionPending() const { return m_selectionPending; }
    Q_INVOKABLE void refine(int channel, int byte);
    Q_INVOKABLE void pin(int x, int y, int channel = -1, int byte = 0, int width = 1,
                         int height = 1);
    Q_INVOKABLE void hover(int x, int y);
    Q_INVOKABLE void viewport(int left, int top, int width, int height, int step);
    Q_INVOKABLE void locate(int by, int at);
    Q_INVOKABLE void unpin();
    Q_INVOKABLE void pngRun(int filter);
    Q_INVOKABLE void rowWindow(int from);
    Q_INVOKABLE QVariantList chunks() const;
    Q_INVOKABLE QVariantMap pngLink(QString offset, int group);
    Q_INVOKABLE QVariantList historyBins() const;
    Q_INVOKABLE QString history(int index) const;
    Q_INVOKABLE QStringList codebook(int alphabet) const;
    Q_INVOKABLE QStringList codes(int alphabet, QString find) const;
    QAbstractItemModel *structure() { return &m_tree; }
    QAbstractItemModel *input() { return &m_input; }
    QAbstractItemModel *output() { return &m_output; }
    QString name() const { return m_path.fileName(); }
    QUrl thumbnail() const;
    Q_INVOKABLE QString pixel(double x, double y) const;
    QString summary() const;
    QStringList formatNames() const;
    Q_INVOKABLE int rawVersion(int mode) const
    {
        return Format(mode) == Format::RawLzma ? 1 : Format(mode) == Format::Lzma2 ? 2 : 0;
    }
    Q_INVOKABLE void applyRaw(int mode, unsigned dictionary, unsigned lc, unsigned lp, unsigned pb,
                              QString size);
    bool canReplay() const
    {
        return m_snapshot && m_snapshot->format <= Format::Gzip && m_snapshot->status != Status::Io;
    }
    bool canInspect() const { return m_selected && m_selected->kind == Kind::Unit; }
    Q_INVOKABLE void inspectUnit();
    QStringList experiments() const;
    bool canCompare() const;
    Q_INVOKABLE void compare();
    Q_INVOKABLE void inspectCandidate(int index);
    int packetCount() const { return int(m_packets.size()); }
    int packetIndex() const;
    Q_INVOKABLE void packet(int index);
    QVariantMap statistics(bool decoded) const;
    QVariantMap wireStats() const { return statistics(false); }
    QVariantMap plainStats() const { return statistics(true); }
    QString detail() const;
    QString selectedId() const { return m_selected ? QString::number(m_selected->id) : QString(); }
    QStringList alternatives() const { return m_alternatives; }
    bool available() const { return m_available; }
    bool busy() const { return m_busy; }
    bool failed() const;
    bool browser() const;
    Q_INVOKABLE void pick(int mode);
    Q_INVOKABLE void open(QUrl path, int mode = 0);
    Q_INVOKABLE void reopen(int mode = 0)
    {
        if (!m_path.isEmpty())
            open(m_path, mode);
    }
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void large(bool enabled, int mode);
    Q_INVOKABLE void choose(QString id);
    Q_INVOKABLE void chooseIndex(QModelIndex index)
    {
        auto id = m_tree.data(index, Qt::UserRole);
        if (id.isValid())
            choose(id.toString());
    }
    Q_INVOKABLE void hit(bool decoded, int row, int column, int bit = -1);
    Q_INVOKABLE void seek(QString offset);
    Q_INVOKABLE void replay(QString offset);
    Q_INVOKABLE QModelIndex treeIndex() const { return m_tree.locate(selectedId()); }
signals:
    void changed();
    void selected();
    void pointChanged();
    void cursorChanged();
    void resolvingChanged();
    void hoverChanged();
    void pinned();
    void rememberStage();
    void revealPixel(int x, int y);
    void scroll(int inputRow, int outputRow);

private:
    void poll();
    bool hasImage() const { return m_snapshot && (m_snapshot->png || m_snapshot->qoi); }
    void qoiStructure(Offset at);
    QVariantMap qoiDetails(const PngReply &r) const;
    QString qoiStats() const;
    void submit();
    void requestTile();
    void remember();
    void selectPixel(int x, int y, int channel, int byte, int width, int height, bool refine);
    void navigate(Locate by, Offset at);
    void acceptPng(PngReply reply);
    void resetPoint();
    // The worker needs a concrete byte for the detailed trace even when
    // the UI has selected the whole pixel. The first channel represents it.
    struct Selection : PngQuery
    {
        bool combined = true;
        int channel() const { return combined ? -1 : int(pixel.channel); }
    };
    Selection m_query;
    PngReply m_reply;
    Offset m_serial = 0, m_hoverId = 0;
    int m_filter = -1;
    std::optional<int> m_pendingFilter;
    bool m_preservePan = false;
    QString m_originalStats, m_pngScope, m_pngFailure;
    QVariantMap m_point;
    std::optional<Selection> m_breadcrumb, m_displayedSample;
    QByteArray m_viewport;
    unsigned m_tileX = 0, m_tileY = 0;
    bool m_replayed = false;
    QString m_hoverText;
    bool m_resolving = false, m_pinned = false, m_selectionPending = false;
    void clear();
    void buildIndex();
    struct Entry
    {
        Range range;
        Offset maxEnd;
        const Node *node;
    };
    using Index = std::vector<Entry>;
    Index m_wire, m_plain;
    std::vector<Offset> m_packets;
    QStringList m_alternatives;
    QUrl m_path;
    Limits m_limits;
    std::vector<Candidate> m_candidates;
    bool m_experiment = false;
    Worker m_worker;
    QTimer m_timer;
    Structure m_tree;
    ByteRows m_input, m_output{ true };
    Offset m_generation = 0;
    unsigned m_requestedUnit = 0;
    Snapshot m_snapshot;
    const Node *m_selected = nullptr;
    bool m_busy = false;
    bool m_available = true;
    int m_mode = 0;
    QString m_message;
};
} // namespace dacoviewer
#endif
