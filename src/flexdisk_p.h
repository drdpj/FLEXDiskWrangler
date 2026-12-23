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
// flexdisk_p.h - what the parts of Flex::Disk share: flexdisk.cpp (reading, Check), flexdisk_map.cpp (the disc map,
// undelete) and flexdisk_write.cpp (changes, the boot loader, new discs).
#pragma once

#include "flexdisk.h"

namespace Flex {

inline int u16(const QByteArray &b, int off) { return int(uchar(b[off])) << 8 | int(uchar(b[off + 1])); }
inline TS tsAt(const QByteArray &b, int off) { return TS(uchar(b[off]), uchar(b[off + 1])); }
inline uint keyOf(const TS &ts) { return uint(ts.t) << 8 | uint(ts.s); }
inline void putTS(QByteArray *b, int off, const TS &ts) { (*b)[off] = char(ts.t); (*b)[off + 1] = char(ts.s); }
inline QByteArray storedName(const QString &name) {
    const int dot = name.indexOf('.');
    const QByteArray n = (dot < 0 ? name : name.left(dot)).toLatin1().left(8);
    const QByteArray x = (dot < 0 ? QString() : name.mid(dot + 1)).toLatin1().left(3);
    return n.leftJustified(8, '\0') + x.leftJustified(3, '\0');
}

inline QString entryName(const QByteArray &e) {
    QByteArray n = e.left(8), x = e.mid(8, 3);
    int z = n.indexOf('\0');
    if (z >= 0) n.truncate(z);
    z = x.indexOf('\0');
    if (z >= 0) x.truncate(z);
    return x.isEmpty() ? QString::fromLatin1(n) : QString::fromLatin1(n) + "." + QString::fromLatin1(x);
}

// A random-access file starts with the sectors of its map: with fewer (its entry says one), the file is damaged.
inline bool roomForMap(int sectors, bool random) { return !random || sectors >= MapSectors; }
inline const char *const NoRoomForMap = "it is a random-access file of 1 sector, but its map takes 2";

} // namespace Flex
