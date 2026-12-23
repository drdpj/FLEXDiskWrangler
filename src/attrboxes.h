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
// attrboxes.h - the tick boxes for a file's protection or access bits in both Properties dialogs (FLEX, UniFLEX).
#pragma once

#include <QCheckBox>
#include <QFormLayout>
#include <QString>
#include <QVector>
#include <algorithm>
#include <initializer_list>

#include <diskwrangler/fs/volume.h>

// A box for each bit: half ticked where the items differ, and left so, unchanged.
class AttrBoxes {
public:
    struct Bit { quint8 bit; const char *key, *label; };          // key: the attribute's name in fs::AttrValues

    // attrs: each item's bits. Greyed out unless enabled.
    AttrBoxes(std::initializer_list<Bit> bits, const QVector<quint8> &attrs, bool enabled, QFormLayout *form) {
        for (const Bit &b : bits) {
            auto *box = new QCheckBox(b.label);
            const auto on = std::count_if(attrs.begin(), attrs.end(), [&](quint8 a) { return a & b.bit; });
            if (on == 0) box->setCheckState(Qt::Unchecked);
            else if (on == attrs.size()) box->setCheckState(Qt::Checked);
            else { box->setTristate(true); box->setCheckState(Qt::PartiallyChecked); }
            box->setEnabled(enabled);
            form->addRow(box);
            m_boxes << Box{b, box};
        }
    }
    // What the boxes change in an item with these bits.
    void changes(quint8 attrs, dw::fs::AttrValues *out) const {
        for (const Box &b : m_boxes) {
            if (b.box->checkState() == Qt::PartiallyChecked) continue;
            const bool want = b.box->checkState() == Qt::Checked;
            if (want != bool(attrs & b.b.bit)) (*out)[b.b.key] = want;
        }
    }

private:
    struct Box { Bit b; QCheckBox *box; };
    QVector<Box> m_boxes;
};
