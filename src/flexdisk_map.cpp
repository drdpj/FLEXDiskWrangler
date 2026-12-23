/*
 * FLEX Disk Wrangler - a tool for FLEX disc images
 * Copyright (C) 2026 Daniel Jameson
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
#include "flexdisk_p.h"

#include <diskwrangler/fs/usage.h>

#include <QHash>
#include <QSet>

namespace Flex {

// ------------------------------------------------------------------------------------------------ the disc map

void Disk::usage(dw::fs::UsageSink *sink) const {
    using dw::fs::Use;
    if (!isAttached()) return;
    const dw::fs::KeepRanges links = {qMakePair(0, 4)};          // the link and the record number stay
    QSet<uint> marked;
    auto mark = [&](const TS &ts, Use u, int owner) {
        if (!inRange(ts)) return;
        marked.insert(keyOf(ts));
        sink->mark(m_disc, offsetOf(ts), SectorSize, u, owner, offsetOf(ts) / SectorSize, SectorSize);
    };
    auto markFree = [&](const TS &ts, int deleted) {
        marked.insert(keyOf(ts));
        sink->markFree(m_disc, offsetOf(ts), SectorSize, links, deleted, offsetOf(ts) / SectorSize, SectorSize);
    };
    for (int s : {1, 2, 4}) mark(TS(0, s), Use::System, -1);
    mark(TS(0, SirSector), Use::Directory, -1);
    for (const TS &ts : m_dirSectors) mark(ts, Use::Directory, -1);
    for (const File &f : m_files) {
        QVector<TS> c;
        QString why;
        chain(f, &c, &why);                                       // as far as it goes when it is broken
        const int owner = sink->owner(dw::fs::Path({f.name}));
        for (const TS &ts : std::as_const(c)) mark(ts, Use::File, owner);
    }

    // deleted files whose chain is still whole in the free chain, claimed by no other (deletedFiles)
    QHash<uint, int> deletedOwner;
    const auto deleted = deletedFiles();
    for (const DeletedFile &g : deleted) {
        if (!g.why.isEmpty()) continue;
        const int owner = sink->owner(dw::fs::Path({g.name}), g.name + " (deleted)", true);
        for (const TS &ts : g.chain) deletedOwner.insert(keyOf(ts), owner);
    }
    const auto free = freeChain();
    // each sector of the free chain free, or a deleted file's (a sector a file or the directory also holds stays theirs:
    // Check reports it)
    for (const TS &ts : free) markFree(ts, deletedOwner.value(keyOf(ts), -1));
    for (int t = 1; t <= m_sir.lastTrack; ++t)
        for (int s = 1; s <= m_sir.sectors; ++s)
            if (!marked.contains(keyOf(TS(t, s)))) mark(TS(t, s), Use::Lost, -1);
}

// The free chain, as Check follows it: to 0/0, or where it leaves the disc or loops.
QVector<TS> Disk::freeChain() const {
    QVector<TS> out;
    QSet<uint> seen;
    for (TS ts = m_sir.firstFree; !ts.isNull() && inRange(ts) && !seen.contains(keyOf(ts));) {
        seen.insert(keyOf(ts));
        out << ts;
        QByteArray b;
        QString e;
        if (!readSector(ts, &b, &e)) break;
        ts = tsAt(b, 0);
    }
    return out;
}

// ------------------------------------------------------------------------------------------------ undelete

// Follows a deleted entry's chain, as far as it runs through free sectors: d.chain, and in d.why what is wrong with
// it, if anything. holder: the file (or the directory) holding a sector.
void Disk::followDeleted(const QSet<uint> &free, const QHash<uint, QString> &holder, DeletedFile *d) const {
    const TS start = tsAt(d->entry, 13), end = tsAt(d->entry, 15);
    const int count = u16(d->entry, 17);
    if (count <= 0 || start.isNull()) {
        d->why = "its entry names no sectors (FLEX marks a file deleted when nothing was written to it)";
        return;
    }
    QSet<uint> seen;
    for (TS ts = start;;) {
        const uint k = keyOf(ts);
        const int n = d->chain.size();
        if (ts.isNull()) d->why = QString("its chain ends after %1 of its %2 sectors").arg(n).arg(count);
        else if (!inRange(ts)) d->why = QString("its chain leaves the disc at sector %1").arg(ts.toString());
        else if (!free.contains(k))
            d->why = holder.contains(k) ? QString("sector %1 is now part of %2").arg(ts.toString(), holder.value(k))
                                        : QString("sector %1 is no longer free").arg(ts.toString());
        else if (seen.contains(k)) d->why = QString("its chain loops at sector %1").arg(ts.toString());
        if (!d->why.isEmpty()) return;
        seen.insert(k);
        d->chain << ts;
        if (ts == end) {
            if (!roomForMap(count, uchar(d->entry[19]) != 0)) d->why = NoRoomForMap;
            else if (n + 1 != count)
                d->why = QString("its chain reaches its last sector %1 after %2 sectors, not its %3")
                             .arg(end.toString()).arg(n + 1).arg(count);
            return;
        }
        if (n + 1 == count) {
            d->why = QString("its chain doesn't reach its last sector %1 in its %2 sectors")
                         .arg(end.toString()).arg(count);
            return;
        }
        QByteArray b;
        QString e;
        if (!readSector(ts, &b, &e)) { d->why = "sector " + ts.toString() + " can't be read"; return; }
        ts = tsAt(b, 0);
    }
}

// A sector two deleted entries both reach: neither can be told to be its.
static void refuseShared(QVector<Disk::DeletedFile> *files) {
    QHash<uint, int> claims;
    for (const Disk::DeletedFile &d : std::as_const(*files))
        if (d.why.isEmpty()) for (const TS &ts : d.chain) claims[keyOf(ts)]++;
    for (Disk::DeletedFile &d : *files) {
        if (!d.why.isEmpty()) continue;
        for (int k = 0; k < files->size() && d.why.isEmpty(); ++k) {
            const Disk::DeletedFile &o = files->at(k);
            if (&o == &d || !o.why.isEmpty()) continue;
            for (const TS &ts : std::as_const(d.chain))
                if (claims.value(keyOf(ts)) > 1 && o.chain.contains(ts)) {
                    d.why = QString("sector %1 is also reached from the deleted %2").arg(ts.toString(), o.name);
                    break;
                }
        }
    }
}

QVector<Disk::DeletedFile> Disk::deletedFiles() const {
    QVector<DeletedFile> out;
    if (!isAttached()) return out;
    QSet<uint> freeSet;
    const auto free = freeChain();
    for (const TS &ts : free) freeSet.insert(keyOf(ts));
    QHash<uint, QString> owner;                                    // a sector -> the file or the directory holding it
    for (const File &f : m_files) {
        QVector<TS> c;
        QString why;
        chain(f, &c, &why);
        for (const TS &ts : std::as_const(c)) owner.insert(keyOf(ts), f.name);
    }
    for (const TS &ts : m_dirSectors) owner.insert(keyOf(ts), "the directory");
    for (const TS &ds : m_dirSectors) {
        QByteArray b;
        QString e;
        if (!readSector(ds, &b, &e)) continue;
        for (int i = 0; i < EntriesPerDirSector; ++i) {
            const QByteArray en = b.mid(16 + i * EntrySize, EntrySize);
            if (!(uchar(en[0]) & 0x80)) continue;
            DeletedFile d;
            d.dirSector = ds;
            d.index = i;
            d.entry = en;
            d.name = "?" + entryName(en).mid(1);
            followDeleted(freeSet, owner, &d);
            out << d;
        }
    }
    refuseShared(&out);
    return out;
}

bool Disk::undelete(const TS &dirSector, int index, const QByteArray &entry, const QString &name, QString *err) {
    if (!isAttached()) { *err = "no disc"; return false; }
    DeletedFile d;
    bool found = false;
    const auto deleted = deletedFiles();
    for (const DeletedFile &x : deleted)
        if (x.dirSector == dirSector && x.index == index) { d = x; found = true; }
    if (!found || d.entry != entry) { *err = "its directory entry has changed since it was listed"; return false; }
    if (!d.why.isEmpty()) { *err = "it can't be restored whole: " + d.why; return false; }
    if (indexOf(name) >= 0) { *err = name + " already exists"; return false; }
    // cut [start .. end] out of the free chain: what linked to start now links to what end linked to
    const TS start = d.chain.first(), end = d.chain.last();
    QByteArray last;
    if (!readSector(end, &last, err)) return false;
    const TS after = tsAt(last, 0);
    TS before;                                                     // 0/0: start is the first free sector
    const QVector<TS> fc = freeChain();
    const int at = fc.indexOf(start);
    if (at < 0) { *err = "it is no longer on the free chain"; return false; }
    if (at > 0) before = fc[at - 1];
    if (before.isNull()) {
        m_sir.firstFree = after;
    } else {
        QByteArray b;
        if (!readSector(before, &b, err)) return false;
        putTS(&b, 0, after);
        if (!writeSector(before, b, err)) return false;
    }
    if (m_sir.lastFree == end) m_sir.lastFree = before;
    if (m_sir.firstFree.isNull()) m_sir.lastFree = TS();         // nothing left free
    m_sir.freeCount = qMax(0, m_sir.freeCount - d.chain.size());
    putTS(&last, 0, TS());                                         // the file's last sector ends its chain again
    if (!writeSector(end, last, err)) return false;
    QByteArray b;
    if (!readSector(dirSector, &b, err)) return false;
    b.replace(16 + index * EntrySize, 11, storedName(name));      // the name; the rest of the entry as it was
    if (!writeSector(dirSector, b, err)) return false;
    if (!writeSirFree(err)) return false;
    return reload(err);
}

bool Disk::eraseDeleted(int *entries, QString *err) {
    if (!isAttached()) { *err = "no disc"; return false; }
    QVector<QByteArray> sectors;
    int lastLive = -1;
    for (int d = 0; d < m_dirSectors.size(); ++d) {
        QByteArray b;
        if (!readSector(m_dirSectors[d], &b, err)) return false;
        sectors << b;
        for (int i = 0; i < EntriesPerDirSector; ++i) {
            const quint8 first = uchar(b[16 + i * EntrySize]);
            if (first != 0 && !(first & 0x80)) lastLive = d * EntriesPerDirSector + i;
        }
    }
    for (int d = 0; d < sectors.size(); ++d) {
        QByteArray w = sectors[d];
        for (int i = 0; i < EntriesPerDirSector; ++i) {
            const int at = 16 + i * EntrySize;
            const quint8 first = uchar(w[at]);
            const bool deleted = first & 0x80;
            if (first != 0 && !deleted) continue;
            const bool keepMark = deleted && d * EntriesPerDirSector + i < lastLive;
            const QByteArray want = keepMark ? QByteArray(1, char(first)) + QByteArray(EntrySize - 1, '\0') : QByteArray(EntrySize, '\0');
            if (w.mid(at, EntrySize) == want) continue;
            w.replace(at, EntrySize, want);
            ++*entries;
        }
        if (w != sectors[d] && !writeSector(m_dirSectors[d], w, err)) return false;
    }
    return reload(err);
}

} // namespace Flex
