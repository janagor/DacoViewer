#include "controller.h"
#include <QImage>
#include <QBuffer>
#ifdef __EMSCRIPTEN__
#  include "budgets.h"
#endif
#include <QFileInfo>
#include <algorithm>
namespace dacoviewer {
QString candidateSummary(const Candidate &candidate)
{
    auto text = QString("%1  ·  block %2  ·  ")
                        .arg(candidate.format == Format::Drl ? "DRL1" : "zlib")
                        .arg(candidate.block);
    if (candidate.status != Status::Complete)
        return text + "Unavailable";
    text += QString("%1 bytes  ·  %2 framing bits")
                    .arg(candidate.wire.size())
                    .arg(candidate.framing);
    if (candidate.partial)
        text += QString(" (partial, %1 unknown bits)").arg(candidate.unknown);
    return text + QString("  ·  %1 ms").arg(candidate.milliseconds, 0, 'f', 2);
}
QStringList Controller::experiments() const
{
    QStringList rows;
    for (const auto &candidate : m_candidates)
        rows.append(candidateSummary(candidate));
    return rows;
}
void Controller::compare()
{
    if (!canCompare())
        return;
    m_busy = true;
    Job job{ m_generation, { }, Format::Raw, m_limits, m_generation };
    job.compare = true;
    m_worker.open(std::move(job));
    m_input.retryPages();
    emit changed();
}
void Controller::inspectCandidate(int index)
{
    if (m_busy || index < 0 || size_t(index) >= m_candidates.size())
        return;
    auto &candidate = m_candidates[size_t(index)];
    if (candidate.status != Status::Complete)
        return;
    clear();
    m_busy = true;
    m_experiment = true;
    Job job{ m_generation, { }, candidate.format, m_limits };
    job.candidate = candidate.wire;
    m_worker.open(std::move(job));
    emit changed();
}
void Controller::large(bool enabled, int mode)
{
    if (browser())
        return;
    m_limits.input = enabled ? 512ULL << 20 : 32ULL << 20;
    m_limits.output = enabled ? 512ULL << 20 : 64ULL << 20;
    reopen(mode);
}
void Controller::packet(int index)
{
    if (index >= 0 && size_t(index) < m_packets.size())
        choose(QString::number(m_packets[size_t(index)]));
}
int Controller::packetIndex() const
{
    if (!m_selected)
        return -1;
    auto it = std::ranges::lower_bound(m_packets, m_selected->id);
    if (it == m_packets.end() || *it != m_selected->id)
        return -1;
    return int(it - m_packets.begin());
}
QVariantMap Controller::statistics(bool decoded) const
{
    if (!m_snapshot)
        return { };
    const auto &s = m_snapshot->stats;
    auto &h = decoded ? s.plain : s.wire;
    auto peak = *std::ranges::max_element(h.frequency);
    QVariantList bins;
    for (auto count : h.frequency)
        bins.append(QVariantMap{ { "count", QString::number(count) },
                                 { "fraction", peak ? double(count) / double(peak) : 0.0 } });
    auto number = [](std::optional<double> metric) {
        return metric ? QString::number(*metric, 'f', 3) : QString("unavailable");
    };
    QString summary = QString("%1 bytes · entropy %2 bits/byte · wire / decoded %3\nFraming %4 "
                              "bits · packets %5 bits · unknown %6 bits")
                              .arg(h.count)
                              .arg(number(h.entropy()))
                              .arg(number(s.ratio()))
                              .arg(s.framing)
                              .arg(s.packet)
                              .arg(s.unknown);
    if (failed() || s.wire.count < m_snapshot->size)
        summary += "\nPartial sample · " + this->summary();
    else if (decoded && m_snapshot->verified < h.count)
        summary += "\nUnverified output";
    return { { "summary", summary }, { "bins", bins } };
}
Controller::Controller()
{
    connect(&m_input, &ByteRows::missing, this, [this](quint64 generation, quint64 at) {
        if (generation == m_generation)
            m_worker.page(generation, at);
    });
#ifdef __EMSCRIPTEN__
    m_limits = browserLimits();
    m_worker.notify = [this] { poll(); };
    m_available = false;
    m_message = "Starting analysis worker…";
#else
    connect(&m_timer, &QTimer::timeout, this, &Controller::poll);
    m_timer.start(15);
#endif
}
void Controller::clear()
{
    ++m_generation;
    m_query = { };
    m_filter = -1;
    m_pendingFilter.reset();
    m_pngFailure.clear();
    m_originalStats.clear();
    resetPoint();
    m_requestedUnit = 0;
    m_busy = false;
    m_input.reset(m_generation, 0);
    m_output.reset(m_generation, 0);
    m_tree.reset({ });
    m_selected = nullptr;
    m_wire.clear();
    m_packets.clear();
    m_plain.clear();
    m_alternatives.clear();
    m_snapshot.reset();
    emit selected();
}
void Controller::open(QUrl path, int mode)
{
    clear();
    m_path = path;
    m_candidates.clear();
    m_experiment = false;
    m_busy = path.isLocalFile();
    m_message = m_busy ? "Reading local file…" : "Select a local file";
    if (m_busy)
#ifdef __EMSCRIPTEN__
        m_worker.open({ m_generation, { }, Format(mode), m_limits });
#else
        m_worker.open({ m_generation, QFileInfo(path.toLocalFile()).filesystemFilePath(),
                        Format(mode), m_limits });
#endif
    else
        m_worker.cancel();
    emit changed();
}
void Controller::cancel()
{
    m_worker.cancel();
    clear();
    if (browser())
        m_path = QUrl();
    m_message = "Cancelled";
    emit changed();
}
void Controller::poll()
{
#ifdef __EMSCRIPTEN__
    if (m_worker.picked())
        open(QUrl::fromLocalFile("Local file"), m_mode);
    if (m_worker.ready() != m_available
        || (m_worker.failed() && m_message != "Worker unavailable")) {
        m_available = m_worker.ready();
        if (!m_available) {
            clear();
            m_path = QUrl();
        }
        m_message = m_available ? "Worker ready" : "Worker unavailable";
        emit changed();
    }
#endif
    while (auto reply = m_worker.poll()) {
        if (auto *pngReply = std::get_if<PngReply>(&*reply)) {
            acceptPng(std::move(*pngReply));
            continue;
        }
        if (auto *comparison = std::get_if<Comparison>(&*reply)) {
            if (comparison->generation == m_generation) {
                m_candidates = std::move(comparison->candidates);
                m_busy = false;
                emit changed();
            }
            continue;
        }
        if (auto *page = std::get_if<PageReply>(&*reply)) {
            if (page->generation != m_generation)
                continue;
            if (m_busy && !m_input.rowCount()) {
                m_input.reset(m_generation, page->data.size());
                m_message = "Analyzing…";
                emit changed();
            }
            m_input.accept(std::move(*page));
            continue;
        }
        auto snapshot = std::get<Snapshot>(*reply);
        if (snapshot->generation != m_generation)
            continue;
#ifdef __EMSCRIPTEN__
        if (!snapshot->size
            && (snapshot->status == Status::Io || snapshot->status == Status::Limit))
            m_path = QUrl();
#endif
        if (m_pendingFilter) {
            if (*m_pendingFilter >= 0 && !snapshot->png && !snapshot->qoi) {
                // A failed candidate has no usable stream. Rebind the worker
                // to the retained original and keep the diagnostic visible.
                auto reason = QString::fromStdString(snapshot->diagnostic);
                pngRun(-1);
                m_pngFailure = "Encoding failed · " + reason;
                continue;
            }
            m_filter = *m_pendingFilter;
            m_pendingFilter.reset();
        }
        m_input.reset(m_generation, snapshot->size);
        m_output.reset(m_generation, snapshot->preview.size(), snapshot);
        m_tree.reset(snapshot);
        m_selected = nullptr;
        m_alternatives.clear();
        m_snapshot = snapshot;
        if (hasImage()) {
            if (!m_query.generation) {
                m_query.generation = m_generation;
                if (snapshot->qoi)
                    m_pinned = m_selectionPending = true;
            }
            m_query.run = m_generation;
            if (m_filter < 0)
                m_originalStats = snapshot->qoi ? qoiStats()
                                                : QString("Original PNG %1 B · IDAT bodies %2 B")
                                                          .arg(snapshot->size)
                                                          .arg(snapshot->png->zlib);
        } else
            resetPoint();
        m_busy = false;
        buildIndex();
        if (hasImage())
            submit();
        // A replacement may omit a record or fail before reaching it. Keep
        // the request in the summary even if the tree cannot restore it.
        auto selection = std::ranges::find_if(snapshot->nodes, [&](const Node &node) {
            return m_requestedUnit && node.kind == Kind::Unit && node.value == m_requestedUnit;
        });
        if (selection != snapshot->nodes.end())
            choose(QString::number(selection->id));
        else
            emit selected();
        emit changed();
    }
    if (auto count = m_worker.pendingRecords(); m_busy && count) {
        auto progress = QString("Loading %1 structure records…").arg(count);
        if (m_message != progress) {
            m_message = progress;
            emit changed();
        }
    }
}
void Controller::buildIndex()
{
    m_wire.clear();
    m_packets.clear();
    m_plain.clear();
    for (auto &node : m_snapshot->nodes) {
        if (node.kind == Kind::End)
            continue;
        if (node.kind == Kind::Packet && m_snapshot->format <= Format::Gzip)
            m_packets.push_back(node.id);
        if (node.bits.length())
            m_wire.push_back({ node.bits, 0, &node });
        if (node.output.length())
            m_plain.push_back({ node.output, 0, &node });
    }
    for (auto *index : { &m_wire, &m_plain }) {
        std::ranges::sort(*index, { }, [](auto &entry) { return entry.range.begin; });
        Offset end = 0;
        for (auto &entry : *index)
            entry.maxEnd = end = std::max(end, entry.range.end);
    }
}
void Controller::hit(bool decoded, int row, int column, int bit)
{
    const auto &model = decoded ? m_output : m_input;
    if (row < 0 || row >= model.rowCount() || column < 0 || column >= 8 || bit > 7)
        return;
    auto at = model.offset(row, column);
    if (m_snapshot && m_snapshot->qoi) {
        if (m_busy || at >= (decoded ? m_snapshot->preview.size() : m_snapshot->size))
            return;
        if (decoded)
            navigate(Locate::Raster, at);
        else if (at < 14 || at >= m_snapshot->size - 8)
            qoiStructure(at);
        else
            navigate(Locate::FileBit, at * 8 + unsigned(std::max(bit, 0)));
        return;
    }
    if (decoded && m_snapshot && m_snapshot->png) {
        locate(int(Locate::Raster), int(at));
        return;
    }
    auto &index = decoded ? m_plain : m_wire;
    Range query = decoded ? Range{ at, at + 1 } : Range{ at * 8, at * 8 + 8 };
    auto it =
            std::ranges::lower_bound(index, query.end, { }, [](auto &e) { return e.range.begin; });
    std::vector<const Node *> hits;
    while (it != index.begin() && (--it)->maxEnd > query.begin) {
        if (it->range.end <= query.begin)
            continue;
        if (!decoded && bit >= 0
            && !it->range.contains(query.begin
                                   + unsigned(it->node->order == Order::Lsb ? bit : 7 - bit)))
            continue;
        hits.push_back(it->node);
    }
    std::ranges::sort(hits, [decoded](auto *a, auto *b) {
        auto rank = [decoded](const Node *n) {
            return std::tuple(n->kind == Kind::Scope || (decoded && n->kind == Kind::Integrity),
                              decoded ? n->output.length() : n->bits.length(), n->id);
        };
        return rank(a) < rank(b);
    });
    m_alternatives.clear();
    for (auto *node : hits)
        m_alternatives.append(QString::number(node->id));
    // Tree retention is independent of the worker's IDAT segment map.
    if (!decoded && m_snapshot && m_snapshot->png && hits.empty()) {
        navigate(Locate::FileBit, query.begin + unsigned(std::max(bit, 0)));
        return;
    }
    if (m_snapshot && m_snapshot->png && !hits.empty() && hits.front()->kind == Kind::Packet) {
        auto first = std::max(hits.front()->bits.begin, query.begin + unsigned(std::max(bit, 0)));
        navigate(Locate::FileBit, first);
        return;
    }
    choose(m_alternatives.value(0));
    if (m_snapshot && m_snapshot->png && m_selected && m_selected->label == "IDAT"
        && at >= m_selected->bits.begin / 8 + 8 && at < m_selected->bits.end / 8 - 4)
        navigate(Locate::FileBit, at * 8 + unsigned(std::max(bit, 0)));
}
void Controller::choose(QString id)
{
    auto key = id.toULongLong();
    auto node = m_snapshot && key && key <= m_snapshot->nodes.size() ? &m_snapshot->nodes[key - 1]
                                                                     : nullptr;
    if (!m_alternatives.contains(id))
        m_alternatives.clear();
    if (m_snapshot && m_snapshot->qoi && node) {
        if (m_busy)
            return;
        if (node->kind == Kind::Packet) {
            navigate(Locate::FileBit, node->bits.begin);
            return;
        }
        qoiStructure(node->bits.begin / 8);
    }
    if (m_snapshot && m_snapshot->png && node) {
        emit pinned();
        if (node->kind == Kind::Packet)
            navigate(Locate::FileBit, node->bits.begin);
        else {
            remember();
            unpin();
        }
    }
    if (node == m_selected) {
        emit selected();
        return;
    }
    m_selected = node;
    m_input.select(node);
    m_output.select(node);
    emit selected();
    if (node)
        emit scroll(m_input.reveal(node->bits.begin / 8),
                    node->output.length() ? m_output.reveal(node->output.begin) : -1);
}
namespace {
std::optional<Offset> parseOffset(QStringView text)
{
    text = text.trimmed();
    const auto hex = text.startsWith(u"0x", Qt::CaseInsensitive);
    bool ok = false;
    auto value = text.toULongLong(&ok, hex ? 16 : 10);
    if (!ok)
        return { };
    return value;
}
} // namespace
void Controller::seek(QString offset)
{
    if (auto at = parseOffset(offset))
        emit scroll(m_input.reveal(*at), -1);
}
bool Controller::failed() const
{
    return m_snapshot && m_snapshot->status != Status::Structure
            && m_snapshot->status != Status::Complete;
}
void Controller::applyRaw(int mode, unsigned dictionary, unsigned lc, unsigned lp, unsigned pb,
                          QString size)
{
    if (!rawVersion(mode))
        return;
    m_limits.dictionary = dictionary;
    m_limits.lc = lc;
    m_limits.lp = lp;
    m_limits.pb = pb;
    m_limits.rawSize = rawVersion(mode) == 1 && !size.trimmed().isEmpty()
            ? parseOffset(size).value_or(UINT64_MAX)
            : UINT64_MAX;
    reopen(mode);
}
QStringList Controller::formatNames() const
{
    QStringList names{ "Detect format" };
    for (size_t i = 1; i <= formats().size(); ++i) {
        for (const auto &entry : formats())
            if (size_t(entry.format) == i)
                names.append(QString::fromUtf8(entry.name.data(), qsizetype(entry.name.size())));
    }
    return names;
}
void Controller::inspectUnit()
{
    if (!canInspect() || m_busy)
        return;
    auto limits = m_limits;
    limits.unit = unsigned(m_selected->value);
    auto generation = m_generation;
    auto format = m_snapshot->format;
    clear();
    m_requestedUnit = limits.unit;
    m_busy = true;
    m_message = QString("Inspecting selection %1…").arg(m_requestedUnit);
    m_worker.open({ m_generation, { }, format, limits, generation });
    emit changed();
}
QUrl Controller::thumbnail() const
{
    if (!m_snapshot || m_snapshot->thumbnail.empty())
        return { };
    auto &a = *m_snapshot;
    QImage image(reinterpret_cast<const uchar *>(a.thumbnail.data()), int(a.thumbWidth),
                 int(a.thumbHeight), QImage::Format_RGBA8888);
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "PNG"))
        return { };
    return QUrl::fromEncoded("data:image/png;base64," + buffer.data().toBase64());
}
QString Controller::pixel(double x, double y) const
{
    if (!m_snapshot || !m_snapshot->width || !(x >= 0 && x < 1 && y >= 0 && y < 1))
        return { };
    auto &a = *m_snapshot;
    if (!a.thumbWidth || !a.thumbHeight)
        return { };
    auto tx = unsigned(x * a.thumbWidth), ty = unsigned(y * a.thumbHeight);
    auto at = (ty * a.thumbWidth + tx) * 4;
    return QString("(%1, %2) · RGBA #%3")
            .arg(tx * a.width / a.thumbWidth)
            .arg(ty * a.height / a.thumbHeight)
            .arg(QString::fromLatin1(
                    QByteArray(reinterpret_cast<const char *>(a.thumbnail.data() + at), 4)
                            .toHex()));
}
QString Controller::summary() const
{
    if (!m_snapshot || m_pendingFilter)
        return m_message;
    const auto &a = *m_snapshot;
    if (a.status == Status::Io && !a.size) {
        auto label = m_requestedUnit ? QString("Selection %1 · ").arg(m_requestedUnit) : QString();
        return label + QString::fromStdString(a.diagnostic);
    }
    QString format;
    for (auto &entry : formats())
        if (entry.format == a.format)
            format = QString::fromUtf8(entry.name.data(), qsizetype(entry.name.size()));
    if (m_requestedUnit) {
        if ((a.format >= Format::Zip && a.format <= Format::TarBzip)
            || a.format == Format::SevenZip)
            format += QString(" · Entry %1").arg(m_requestedUnit);
        else if (!a.unit)
            format += QString(" · Selection %1").arg(m_requestedUnit);
    }
    QString state = a.status == Status::Structure ? "Structure only · unchecked"
            : a.status == Status::Complete        ? "Complete"
                                                  : QString::fromStdString(a.diagnostic);
    if (a.errorBit)
        state += " at bit " + QString::number(*a.errorBit);
    auto text = QString("%1   ·   %2 bytes   ·   %3   ·   %4 delivered / %5 verified")
                        .arg(format)
                        .arg(a.size)
                        .arg(state)
                        .arg(a.delivered)
                        .arg(a.verified);
    if (a.qoi)
        text = QString("QOI   ·   %1 bytes   ·   Structurally valid   ·   %2 raster bytes")
                       .arg(a.size)
                       .arg(a.delivered);
    if (!a.description.empty())
        text += "   ·   " + QString::fromStdString(a.description);
    if (a.members && a.format <= Format::Gzip)
        text += QString("   ·   %1 verified members").arg(a.members);
    if (m_filter >= 0)
        text.prepend("Generated ");
    if (m_experiment)
        text.prepend("New encoding · ");
    if (a.blocks && !a.qoi)
        text += QString(a.format == Format::Png ? "   ·   %1 chunks" : "   ·   %1 blocks")
                        .arg(a.blocks);
    if (a.preview.size() < a.delivered)
        text += "   ·   Preview capped";
    if (a.omitted)
        text += QString("   ·   %1 records omitted").arg(a.omitted);
    return text;
}
QString Controller::detail() const
{
    if (!m_pngScope.isEmpty())
        return m_pngScope;
    if (!m_selected && m_point.contains("error"))
        return m_point.value("error").toString();
    if (!m_selected && m_point.value("blockOnly").toBool())
        return m_point.value("operation").toString();
    if (!m_selected && m_point.value("pinned").toBool())
        return m_point.value("rowDescription", m_point.value("pixel")).toString() + "\n"
                + m_point.value("operation").toString();
    if (!m_selected)
        return "Select a field or byte to inspect its location.";
    auto &n = *m_selected;
    QString text = QString::fromStdString(n.label);
    text += QString("   ·   value %1\nInput bits [%2, %3)   ·   %4 bits")
                    .arg(n.value)
                    .arg(n.bits.begin)
                    .arg(n.bits.end)
                    .arg(n.bits.length());
    if (n.output.length())
        text += QString("\nOutput [%1, %2)   ·   %3")
                        .arg(n.output.begin)
                        .arg(n.output.end)
                        .arg(n.kind == Kind::Integrity     ? "Covered by integrity check"
                                     : n.kind == Kind::End ? "Stream extent"
                                     : n.mapping == Mapping::Enclosing ? "Enclosing range"
                                     : n.verified                      ? "Verified"
                                     : n.mapping == Mapping::Exact     ? "Exact · unchecked"
                                                                       : "Proposed");
    else
        text += "\nNo linked output";
    if (n.label == "Repeat")
        text += "\nRepeat the following byte " + QString::number(n.output.length()) + " times.";
    if (n.label == "Match" && n.output.length())
        text += QString("\nHistory [%1, %2) · length code %3 bits, distance code %4 bits")
                        .arg(n.dependency.begin)
                        .arg(n.dependency.end)
                        .arg(n.codeBits.length())
                        .arg(n.distanceBits.length());
    if (!n.text.empty())
        text += "\n" + QString::fromStdString(n.text);
    if (n.member)
        text += QString("\nMember %1").arg(n.member);
    if (n.sequence)
        text += QString("\nEvent %1 · block %2").arg(n.sequence).arg(n.block);
    if (n.label == "Literal" && n.output.length())
        text += "\nCopy literal bytes from the packet.";
    if (n.kind == Kind::Integrity)
        text += "\nIntegrity field. Check the stream status for validation.";
    if (m_snapshot && m_snapshot->png) {
        if (n.kind == Kind::Packet && m_point.value("pinned").toBool()) {
            text.replace("No linked output",
                         "Filtered bytes · " + m_point.value("operation").toString());
            text += "\n" + m_point.value("logical").toString();
        } else if (n.kind != Kind::Packet) {
            text += "\nEnclosing structure · no unique pixel link.";
            if (n.label == "CRC32")
                text += " Checks chunk type and body.";
            if (n.label.starts_with("Adler-32"))
                text += " Checks all inflated scanlines.";
        }
    }
    return text;
}
} // namespace dacoviewer
void dacoviewer::Controller::replay(QString offset)
{
    const auto at = parseOffset(offset);
    if (!at || !canReplay() || *at >= m_snapshot->size || *at >= m_limits.input)
        return;
    auto format = m_snapshot->format;
    auto generation = m_generation;
    auto limits = m_limits;
    limits.detailFrom = *at;
    clear();
    m_busy = true;
    m_message = "Replaying from stream start…";
    m_worker.open({ m_generation, { }, format, limits, generation });
    emit changed();
}
bool dacoviewer::Controller::canCompare() const
{
#ifdef DACOVIEWER_CODEC
    return !m_busy && canReplay() && m_snapshot->size <= (1u << 20) && !m_experiment
            && m_snapshot->status != Status::Io;
#else
    return false;
#endif
}
bool dacoviewer::Controller::browser() const
{
#ifdef __EMSCRIPTEN__
    return true;
#else
    return false;
#endif
}
void dacoviewer::Controller::pick(int mode)
{
    m_mode = mode;
#ifdef __EMSCRIPTEN__
    if (m_available)
        m_worker.pick();
#endif
}
