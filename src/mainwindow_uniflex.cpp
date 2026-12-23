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

#include <diskwrangler/ui/treecolumns.h>

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QTextBrowser>
#include <QVBoxLayout>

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

// Properties of UniFLEX files and directories: what the fdn says, and what can be changed: the name (one item), the
// seven access bits and the owner. The kit applies the changes, each item in its own transaction.
bool MainWindow::uniflexProperties(const QVector<Item> &items, PropertiesEdit *edit) {
    const UniFlex::Fs &fs = *m_doc.uniflex();
    struct It { Item item; UniFlex::Fdn f; };
    QVector<It> its;
    QStringList l;
    for (const Item &i : items) {
        const int n = fs.find(i.path.parts);
        if (n < 0) continue;
        const UniFlex::Node &node = fs.nodes()[n];
        const UniFlex::Fdn *f = fs.fdnOf(node);
        if (its.size() < 20) l << "<h3>/" + UniFlex::printable(i.path.toString()).toHtmlEscaped() + "</h3>";
        if (!f) { if (its.size() < 20) l << "<b>Problem:</b> " + node.problem.toHtmlEscaped(); continue; }
        its << It{i, *f};
        if (its.size() > 20) continue;
        l << QString("<b>Type:</b> %1").arg(f->typeText().toHtmlEscaped());
        if (!f->isDir() && !f->isDevice()) {
            QVector<qint64> data, indirect;
            QString why;
            const bool ok = fs.blocksOf(*f, &data, &indirect, nullptr, &why);
            int holes = 0;
            for (qint64 b : std::as_const(data)) if (!b) ++holes;
            l << QString("<b>Size:</b> %1 bytes").arg(f->size) +
                     (ok ? QString(", %1 block%2%3%4").arg(data.size() - holes).arg(data.size() - holes == 1 ? "" : "s")
                               .arg(indirect.isEmpty() ? QString() : QString(" and %1 indirect").arg(indirect.size()),
                                    holes ? QString(" (%1 never written)").arg(holes) : QString())
                         : QString());
        }
        l << QString("<b>Links:</b> %1; <b>fdn:</b> %2").arg(f->links).arg(f->number);
        l << QString("<b>Modified:</b> %1").arg(f->when().isValid() ? f->when().toLocalTime().toString("d MMMM yyyy hh:mm:ss") : QString("no time"));
        if (!node.problem.isEmpty()) l << "<b style=\"color:#b00000\">Problem:</b> " + node.problem.toHtmlEscaped();
    }
    if (its.size() > 20) l << QString("<p>... and %1 more</p>").arg(its.size() - 20);
    if (its.isEmpty()) return false;
    const bool w = writable(0);
    QDialog dlg(this);
    dlg.setWindowTitle(its.size() == 1 ? "Properties - " + UniFlex::printable(its[0].item.path.name()) : QString("Properties - %1 items").arg(its.size()));
    dlg.resize(560, 520);
    auto *tb = new QTextBrowser;
    tb->setHtml(l.join("<br>"));
    auto *fl = new QFormLayout;
    QLineEdit *name = nullptr;
    if (its.size() == 1 && !(its[0].item.path.parts.size() == 1 && its[0].f.number == 2)) {
        name = new QLineEdit(its[0].item.path.name());
        name->setMaxLength(UniFlex::NameLength);
        name->setReadOnly(!w);
        fl->addRow("Name", name);
    }
    struct Box { quint8 bit; const char *key, *label; QCheckBox *cb; };
    QVector<Box> boxes = {{UniFlex::OwnerRead, "ownerRead", "Owner: read (r)", nullptr},
                          {UniFlex::OwnerWrite, "ownerWrite", "Owner: write (w)", nullptr},
                          {UniFlex::OwnerExecute, "ownerExecute", "Owner: execute, or search a directory (x)", nullptr},
                          {UniFlex::OthersRead, "othersRead", "Others: read (R)", nullptr},
                          {UniFlex::OthersWrite, "othersWrite", "Others: write (W)", nullptr},
                          {UniFlex::OthersExecute, "othersExecute", "Others: execute, or search a directory (X)", nullptr},
                          {UniFlex::SetUserId, "setUserId", "Runs with its owner's user id (s)", nullptr}};
    for (Box &b : boxes) {
        b.cb = new QCheckBox(b.label);
        int on = 0;
        for (const It &i : std::as_const(its)) if (i.f.access & b.bit) ++on;
        if (on == 0) b.cb->setCheckState(Qt::Unchecked);
        else if (on == its.size()) b.cb->setCheckState(Qt::Checked);
        else { b.cb->setTristate(true); b.cb->setCheckState(Qt::PartiallyChecked); }
        b.cb->setEnabled(w);
        fl->addRow(b.cb);
    }
    auto *owner = new QLineEdit;
    bool sameOwner = true;
    for (const It &i : std::as_const(its)) if (i.f.owner != its[0].f.owner) sameOwner = false;
    owner->setText(sameOwner ? QString::number(its[0].f.owner) : QString());
    owner->setPlaceholderText(sameOwner ? QString() : "(different owners: leave empty to keep them)");
    owner->setReadOnly(!w);
    fl->addRow("Owner (user id)", owner);
    auto *bb = new QDialogButtonBox(w ? QDialogButtonBox::Ok | QDialogButtonBox::Cancel : QDialogButtonBox::Close);
    auto *lay = new QVBoxLayout(&dlg);
    lay->addWidget(tb);
    lay->addLayout(fl);
    if (!w) lay->addWidget(new QLabel("Read-only: " + readOnlyReason(0)));
    lay->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted || !w) return false;
    edit->eachOnItsOwn = true;
    for (const It &i : std::as_const(its)) {
        PropertyChange c;
        c.item = i.item;
        for (const Box &b : boxes) {
            if (b.cb->checkState() == Qt::PartiallyChecked) continue;
            const bool want = b.cb->checkState() == Qt::Checked;
            if (want != bool(i.f.access & b.bit)) c.attrs[b.key] = want;
        }
        const QString o = owner->text().trimmed();
        if (!o.isEmpty() && o != QString::number(i.f.owner)) c.attrs["owner"] = o;
        if (name && !name->text().isEmpty() && name->text() != i.item.path.name()) c.to = i.item.path.parent().child(name->text());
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
