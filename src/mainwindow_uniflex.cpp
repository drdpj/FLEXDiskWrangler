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
#include "mainwindow.h"

#include "attrboxes.h"

#include <diskwrangler/ui/treecolumns.h>

#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <algorithm>

// ------------------------------------------------------------------------------------------- UniFLEX discs

void MainWindow::decorateUniflexRow(QTreeWidgetItem *it, const dw::fs::Entry &e) const {
    it->setText(0, UniFlex::printable(e.name));
    const UniFlex::Fdn *f = m_doc.uniflex()->fdn(e.attrs.value("fdn").toInt());
    if (f) {
        it->setText(1, f->accessText());
        dw::setNumCell(it, 2, QString::number(f->owner));
        dw::setNumCell(it, 3, QString::number(f->links));
        if (f->isDevice()) it->setText(4, f->typeText());
        else if (!f->isDir()) dw::setNumCell(it, 4, QString::number(f->size));
        dw::setNumCell(it, 6, QString::number(f->number));
    }
    if (e.modified.isValid()) it->setText(5, e.modified.toLocalTime().toString("yyyy-MM-dd hh:mm"));
    if (!e.problem.isEmpty()) {
        it->setToolTip(0, e.problem);
        it->setForeground(0, QColor(0xb00000));
    }
}

// What the fdn says of a file or directory, for the top of Properties.
static QStringList itemInfo(const UniFlex::Fs &fs, const UniFlex::Node &node, const UniFlex::Fdn &f) {
    QStringList l;
    l << QString("<b>Type:</b> %1").arg(f.typeText().toHtmlEscaped());
    if (!f.isDir() && !f.isDevice()) {
        QVector<qint64> data, indirect;
        QString why, size = QString("<b>Size:</b> %1 bytes").arg(f.size);
        if (fs.blocksOf(f, &data, &indirect, nullptr, &why)) {
            const auto holes = data.count(0), held = data.size() - holes;
            size += QString(", %1 block%2").arg(held).arg(held == 1 ? "" : "s");
            if (!indirect.isEmpty()) size += QString(" and %1 indirect").arg(indirect.size());
            if (holes) size += QString(" (%1 never written)").arg(holes);
        }
        l << size;
    }
    l << QString("<b>Links:</b> %1; <b>fdn:</b> %2").arg(f.links).arg(f.number);
    l << QString("<b>Modified:</b> %1")
             .arg(f.when().isValid() ? f.when().toLocalTime().toString("d MMMM yyyy hh:mm:ss") : QString("no time"));
    if (!node.problem.isEmpty()) l << "<b style=\"color:#b00000\">Problem:</b> " + node.problem.toHtmlEscaped();
    return l;
}

// What Properties says of these items (the first 20; the others are only counted), and those that have an fdn, with it.
QStringList MainWindow::uniflexFacts(const QVector<Item> &items, QVector<Item> *found,
                                     QVector<UniFlex::Fdn> *fdns) const {
    const UniFlex::Fs &fs = *m_doc.uniflex();
    const int shown = 20;
    QStringList l;
    for (const Item &i : items) {
        const int n = fs.find(i.path.parts);
        if (n < 0) continue;
        const UniFlex::Node &node = fs.nodes()[n];
        const UniFlex::Fdn *f = fs.fdnOf(node);
        if (found->size() < shown) {
            l << "<h3>/" + UniFlex::printable(i.path.toString()).toHtmlEscaped() + "</h3>";
            if (f) l << itemInfo(fs, node, *f);
            else l << "<b>Problem:</b> " + node.problem.toHtmlEscaped();
        }
        if (!f) continue;
        *found << i;
        *fdns << *f;
    }
    if (found->size() > shown) l << QString("<p>... and %1 more</p>").arg(found->size() - shown);
    return l;
}

// Properties of UniFLEX files and directories: what the fdn says, and what can be changed: the name (one item), the
// seven access bits and the owner. The kit applies the changes, each item in its own transaction.
bool MainWindow::uniflexProperties(const QVector<Item> &items, PropertiesEdit *edit) {
    QVector<Item> its;
    QVector<UniFlex::Fdn> fdns;
    const QStringList facts = uniflexFacts(items, &its, &fdns);
    if (its.isEmpty()) return false;
    QVector<quint8> access;
    for (const UniFlex::Fdn &f : std::as_const(fdns)) access << f.access;
    const bool w = writable(0);
    QDialog dlg(this);
    dlg.setWindowTitle(its.size() == 1 ? "Properties - " + UniFlex::printable(its[0].path.name())
                                       : QString("Properties - %1 items").arg(its.size()));
    dlg.resize(560, 520);
    auto *tb = new QTextBrowser;
    tb->setHtml(facts.join("<br>"));
    auto *form = new QFormLayout;
    QLineEdit *name = nullptr;
    if (its.size() == 1 && !(its[0].path.parts.size() == 1 && fdns[0].number == 2)) {
        name = new QLineEdit(its[0].path.name());
        name->setMaxLength(UniFlex::NameLength);
        name->setReadOnly(!w);
        form->addRow("Name", name);
    }
    const AttrBoxes boxes({{UniFlex::OwnerRead, "ownerRead", "Owner: read (r)"},
                           {UniFlex::OwnerWrite, "ownerWrite", "Owner: write (w)"},
                           {UniFlex::OwnerExecute, "ownerExecute", "Owner: execute, or search a directory (x)"},
                           {UniFlex::OthersRead, "othersRead", "Others: read (R)"},
                           {UniFlex::OthersWrite, "othersWrite", "Others: write (W)"},
                           {UniFlex::OthersExecute, "othersExecute", "Others: execute, or search a directory (X)"},
                           {UniFlex::SetUserId, "setUserId", "Runs with its owner's user id (s)"}}, access, w, form);
    const bool sameOwner = std::all_of(fdns.cbegin(), fdns.cend(),
                                       [&](const UniFlex::Fdn &f) { return f.owner == fdns[0].owner; });
    auto *owner = new QLineEdit(sameOwner ? QString::number(fdns[0].owner) : QString());
    owner->setPlaceholderText(sameOwner ? QString() : "(different owners: leave empty to keep them)");
    owner->setReadOnly(!w);
    form->addRow("Owner (user id)", owner);
    auto *lay = new QVBoxLayout(&dlg);
    lay->addWidget(tb);
    lay->addLayout(form);
    if (!acceptEdit(&dlg, lay, w)) return false;
    edit->eachOnItsOwn = true;
    for (int k = 0; k < its.size(); ++k) {
        PropertyChange c;
        c.item = its[k];
        boxes.changes(fdns[k].access, &c.attrs);
        const QString o = owner->text().trimmed();
        if (!o.isEmpty() && o != QString::number(fdns[k].owner)) c.attrs["owner"] = o;
        if (name && !name->text().isEmpty() && name->text() != its[k].path.name())
            c.to = its[k].path.parent().child(name->text());
        edit->changes << c;
    }
    return true;
}

// Edit > Volume name on a UniFLEX disc: the SIR's pack name and file system name (14 characters each) and number.
bool MainWindow::uniflexVolume(VolumeEdit *edit) {
    const UniFlex::Sir &s = m_doc.uniflex()->sir();
    QDialog d(this);
    d.setWindowTitle("Volume name");
    auto *fl = new QFormLayout;
    auto *pack = new QLineEdit(s.packNameText());
    pack->setMaxLength(UniFlex::NameLength);
    auto *fsName = new QLineEdit(s.fsNameText());
    fsName->setMaxLength(UniFlex::NameLength);
    auto *number = new QSpinBox;
    number->setRange(0, 65535);
    number->setValue(s.number);
    fl->addRow("Pack name", pack);
    fl->addRow("File system name", fsName);
    fl->addRow("File system number", number);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *lay = new QVBoxLayout(&d);
    lay->addLayout(fl);
    lay->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return false;
    edit->values = {{"label", pack->text()}, {"fsName", fsName->text()}, {"number", number->value()}};
    edit->title = "Volume name";
    return true;
}

void MainWindow::uniflexInfo() {
    const UniFlex::Fs &fs = *m_doc.uniflex();
    const UniFlex::Sir &s = fs.sir();
    auto when = [](quint32 t) { const QDateTime d = UniFlex::timeOf(t); return d.isValid() ? d.toLocalTime().toString("d MMMM yyyy hh:mm") : QString("no time"); };
    auto name = [](const QString &n) { return n.isEmpty() ? QString("none") : "\"" + n.toHtmlEscaped() + "\""; };
    QStringList l;
    l << "<h3>" + QFileInfo(m_doc.path()).fileName().toHtmlEscaped() + "</h3>";
    l << containerLine(m_doc.container()) + QString(" (%1 blocks of 512)").arg(fs.imageBlocks());
    l << QString("<b>Pack name:</b> %1; <b>file system:</b> %2, number %3")
             .arg(name(s.packNameText()), name(s.fsNameText()), QString::number(s.number));
    l << QString("<b>Volume:</b> blocks 0-%1: the boot block, the SIR, %2 blocks of fdns (%3 fdns), then the files from block %4")
             .arg(s.lastBlock).arg(s.fdnBlocks).arg(s.fdnCount()).arg(s.firstDataBlock());
    l << (s.swapSize ? QString("<b>Swap space:</b> %1 blocks from block %2").arg(s.swapSize).arg(s.swapStart) : QString("<b>Swap space:</b> none"));
    l << QString("<b>Disc:</b> %1").arg(s.winchester() ? QString("a Winchester") : QString("%1 density, %2 sided")
                                                      .arg(s.density ? "double" : "single", s.sides ? "double" : "single"));
    l << QString("<b>Made:</b> %1; <b>last updated:</b> %2").arg(when(s.created), when(s.updated));
    l << QString("<b>Free:</b> %1 blocks, %2 fdns").arg(s.freeBlocks).arg(s.freeFdns);
    l << QString("<b>Files:</b> %1 files in %2 directories").arg(fs.fileCount()).arg(fs.dirCount() + 1);
    if (s.flawed) l << QString("<b>Flawed blocks:</b> %1").arg(s.flawed);
    if (fs.shortImage()) l << QString("<b>The image is short:</b> it ends at block %1, before the volume does").arg(fs.imageBlocks() - 1);
    if (const QString sides = m_doc.disc().sameSidesWarning(); !sides.isEmpty()) l << "<b>Note:</b> " + sides;
    if (autoAnswer) { showMessage("info shown"); return; }
    QDialog dlg(this);
    dlg.setWindowTitle("Disc information");
    dlg.resize(560, 360);
    auto *tb = new QTextBrowser;
    tb->setHtml(l.join("<br>"));
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *lay = new QVBoxLayout(&dlg);
    lay->addWidget(tb);
    lay->addWidget(bb);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    dlg.exec();
}
