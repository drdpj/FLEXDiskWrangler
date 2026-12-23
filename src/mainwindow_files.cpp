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

#include "hostpolicy.h"
#include "viewer.h"

#include <diskwrangler/app/appsettings.h>
#include <diskwrangler/ui/dragoutmime.h>
#include <diskwrangler/xfer/mime.h>
#include <diskwrangler/xfer/hostread.h>
#include <diskwrangler/xfer/retrofiles.h>

#include <QCheckBox>
#include <QDataStream>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QTimer>
#include <QVBoxLayout>

// ------------------------------------------------------------------------------------------- copying out

std::shared_ptr<dw::xfer::HostPolicy> MainWindow::hostPolicy(const QVector<dw::TransferItem> &) const {
    return std::make_shared<Flex::HostPolicy>();
}

void MainWindow::viewSelected() {
    const QVector<Item> items = selectedFiles();
    if (items.size() != 1) return;
    QVector<dw::TransferItem> files;
    QString err;
    if (!exportItems(items, &files, &err)) { message("View", err); return; }
    auto *v = new ViewerDialog(UniFlex::printable(items[0].path.name()), files[0].data, this, hasUniflex() ? "uniflex" : "flex");
    v->setAttribute(Qt::WA_DeleteOnClose);
    v->show();
}

void MainWindow::copySelected() {
    const QVector<Item> chosen = selectedFiles();
    if (chosen.isEmpty()) { showMessage("Select the files to copy."); return; }
    QVector<dw::TransferItem> items;
    QString err;
    if (!exportItems(chosen, &items, &err)) { message("Copy", err); return; }
    const int n = publishCopy(items, dragSpec());
    showMessage(QString("Copied %1 file%2 - paste %3 into a folder on the desktop or another program.")
                    .arg(n).arg(n == 1 ? "" : "s").arg(n == 1 ? "it" : "them"));
}

// Properties: what the directory says about each file, its name (one file) and its protection; the kit applies what
// changes in one transaction. The random-access flag and the sectors are shown, not changed.
bool MainWindow::propertiesEditor(const QVector<Item> &items, PropertiesEdit *edit) {
    if (!hasDisc() || items.isEmpty()) return false;
    if (autoAnswer) { showMessage("properties shown"); return false; }
    if (hasUniflex()) return uniflexProperties(items, edit);
    QVector<Flex::File> files;
    for (const Item &i : items) {
        const int k = m_doc.disk()->indexOf(i.path.name());
        if (k >= 0) files << m_doc.disk()->files()[k];
    }
    if (files.isEmpty()) return false;
    const bool w = writable(0);
    QDialog d(this);
    d.setWindowTitle(files.size() == 1 ? "Properties - " + files[0].name : QString("Properties - %1 files").arg(files.size()));
    auto *fl = new QFormLayout;
    QLineEdit *name = nullptr;
    if (files.size() == 1) {
        const Flex::File &f = files[0];
        name = new QLineEdit(f.name);
        name->setReadOnly(!w);
        fl->addRow("Name", name);
        fl->addRow("Size", new QLabel(QString("%1 sectors, %2 bytes of data%3").arg(f.sectors).arg(f.size())
                                          .arg(f.isRandom() ? "; random access (2 map sectors)" : QString())));
        fl->addRow("Sectors", new QLabel(QString("from %1 to %2").arg(f.start.toString(), f.end.toString())));
        const QDate dt = f.date();
        fl->addRow("Date", new QLabel(dt.isValid() ? dt.toString("d MMMM yyyy") : QString("none")));
        if (!f.problem.isEmpty()) {
            auto *pl = new QLabel(f.problem);
            pl->setStyleSheet("color: #b00000");
            fl->addRow("Problem", pl);
        }
    }
    struct Box { quint8 bit; const char *key, *label; QCheckBox *cb; };
    QVector<Box> boxes = {{Flex::WriteProtect, "write", "Write-protected (W)", nullptr},
                          {Flex::DeleteProtect, "delete", "Delete-protected (D)", nullptr},
                          {Flex::ReadProtect, "read", "Read-protected (R)", nullptr},
                          {Flex::CatalogProtect, "catalog", "Catalogue-protected: left out of CAT (C)", nullptr}};
    for (Box &b : boxes) {
        b.cb = new QCheckBox(b.label);
        int on = 0;
        for (const Flex::File &f : std::as_const(files)) if (f.attr & b.bit) ++on;
        if (on == 0) b.cb->setCheckState(Qt::Unchecked);
        else if (on == files.size()) b.cb->setCheckState(Qt::Checked);
        else { b.cb->setTristate(true); b.cb->setCheckState(Qt::PartiallyChecked); }
        b.cb->setEnabled(w);
        fl->addRow(b.cb);
    }
    auto *bb = new QDialogButtonBox(w ? QDialogButtonBox::Ok | QDialogButtonBox::Cancel : QDialogButtonBox::Close);
    auto *lay = new QVBoxLayout(&d);
    lay->addLayout(fl);
    if (!w) lay->addWidget(new QLabel("Read-only: " + readOnlyReason(0)));
    lay->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted || !w) return false;
    for (const Flex::File &f : std::as_const(files)) {
        PropertyChange c;
        c.item = Item(0, dw::fs::Path({f.name}));
        for (const Box &b : boxes) {
            if (b.cb->checkState() == Qt::PartiallyChecked) continue;
            const bool want = b.cb->checkState() == Qt::Checked;
            if (want != bool(f.attr & b.bit)) c.attrs[b.key] = want;
        }
        const QString newName = name ? name->text().trimmed().toUpper() : f.name;
        if (!newName.isEmpty() && newName != f.name) c.to = dw::fs::Path({newName});
        edit->changes << c;
    }
    return true;
}

// ------------------------------------------------------------------------------------------- copying in

// Host files (Add files, a drop, Paste of a file manager's copy), read by the core's one reader with this program's
// size limit; a folder's files are added flat (FLEX has no folders).
dw::fs::Path MainWindow::importTarget(QTreeWidgetItem *row) const {
    if (!hasUniflex()) return dw::fs::Path();
    if (!row) if (dw::ui::VolumePane *p = const_cast<MainWindow *>(this)->pane("uniflex")) row = p->currentItem();
    if (!row) return dw::fs::Path();
    const dw::ui::PaneRow r = dw::ui::VolumePane::rowOf(row);
    if (!r.valid() || r.root) return dw::fs::Path();
    return r.isFile() ? r.path.parent() : r.path;
}

void MainWindow::importPaths(const QStringList &paths) { importPaths(paths, importTarget()); }

void MainWindow::importPaths(const QStringList &paths, const dw::fs::Path &dir) {
    if (!hasDisc()) return;
    if (!writable(0)) { message("Add files", "The disc is read-only: " + readOnlyReason(0)); return; }
    QVector<dw::xfer::HostReadError> errors;
    const QVector<dw::TransferItem> items = dw::xfer::readHost(paths, Flex::hostRead(), &errors);
    QVector<dw::xfer::ImportError> readErrors;
    for (const dw::xfer::HostReadError &e : std::as_const(errors)) {
        dw::xfer::ImportError ie;
        ie.kind = dw::xfer::ImportError::Failed;
        ie.why = e.kind == dw::xfer::HostReadError::TooLarge ? "too large for the disc"
               : e.kind == dw::xfer::HostReadError::NotFound ? "no such file or folder" : "cannot read (" + e.reason + ")";
        ie.message = QFileInfo(e.path).fileName() + ": " + ie.why;
        ie.from = e.path;
        readErrors << ie;
    }
    if (items.isEmpty() && readErrors.isEmpty()) return;
    importItems(0, hasUniflex() ? dir : dw::fs::Path(), items, {}, readErrors);
}

// Retro-files JSON: dropped from another program, or pasted.
void MainWindow::importJson(const QByteArray &json) { importJson(json, importTarget()); }

void MainWindow::importJson(const QByteArray &json, const dw::fs::Path &dir) {
    if (!hasDisc()) return;
    if (!writable(0)) { message("Add files", "The disc is read-only: " + readOnlyReason(0)); return; }
    QVector<dw::TransferItem> items;
    QString err;
    if (!dw::xfer::readJson(json, &items, &err)) { message("Add files", err); return; }
    importItems(0, hasUniflex() ? dir : dw::fs::Path(), items);
}

// Where a drop goes: the directory dropped on (a file: its directory), the root when dropped below the rows. Never the
// selected row: that is usually what is being dragged.
dw::fs::Path MainWindow::dropTarget(QTreeWidgetItem *row) const {
    if (!hasUniflex() || !row) return dw::fs::Path();
    return importTarget(row);
}

// The DW_MIME_ITEMS of a drag from a FLEX pane: the window it came from and its items (mount, path).
QByteArray MainWindow::itemsPayload(quint64 window, const QVector<Item> &items) {
    QByteArray payload;
    QDataStream ds(&payload, QIODevice::WriteOnly);
    ds << quint64(window) << qint32(items.size());
    for (const Item &it : items) ds << qint32(it.mount) << it.path.parts;
    return payload;
}

bool MainWindow::readItemsPayload(const QByteArray &payload, quint64 *window, QVector<Item> *items) {
    QDataStream ds(payload);
    qint32 n = 0;
    ds >> *window >> n;
    if (ds.status() != QDataStream::Ok || n < 0 || n > 1000000) return false;
    items->clear();
    for (qint32 k = 0; k < n; ++k) {
        qint32 mount = 0;
        QStringList parts;
        ds >> mount >> parts;
        if (ds.status() != QDataStream::Ok) return false;
        *items << Item(mount, dw::fs::Path(parts));
    }
    return true;
}

// Items dragged from a window of this program and dropped on this one: moved within this UniFLEX disc, copied from
// any other.
void MainWindow::dropItems(quint64 fromWindow, const QVector<Item> &items, const dw::fs::Path &dir) {
    if (!hasDisc() || items.isEmpty()) return;
    QString err;
    if (fromWindow == id()) {
        int moved = 0;
        if (!moveItems(items, dir, &moved, &err)) { message("Move", err); return; }
        const QString where = dir.isRoot() ? QString("the root") : "/" + dir.toString();
        showMessage(moved ? QString("Moved %1 item%2 to %3.").arg(moved).arg(moved == 1 ? "" : "s").arg(where)
                          : "Nothing moved: already in " + where + ".");
        return;
    }
    MainWindow *src = byId(fromWindow);
    if (!src || !src->hasDisc()) { message("Add files", "The window the files came from has closed."); return; }
    if (!writable(0)) { message("Add files", "The disc is read-only: " + readOnlyReason(0)); return; }
    QVector<dw::TransferItem> t;
    if (!src->exportItems(items, &t, &err)) { message("Add files", err); return; }
    importItems(0, hasUniflex() ? dir : dw::fs::Path(), t);
}

// UniFLEX: items moved into dir, all in one transaction (all or none). An item already in dir stays; a name dir already
// has is refused (a move never replaces), as is a directory into itself or one inside it (Writer::rename).
bool MainWindow::moveItems(const QVector<Item> &items, const dw::fs::Path &dir, int *moved, QString *err) {
    *moved = 0;
    if (!hasUniflex()) { *err = "a FLEX disc has one directory"; return false; }
    if (!writable(0)) { *err = "read-only: " + readOnlyReason(0); return false; }
    const UniFlex::Fs *fs = m_doc.uniflex();
    const int d = fs->find(dir.parts);
    const UniFlex::Fdn *df = d >= 0 ? fs->fdnOf(fs->nodes()[d]) : nullptr;
    if (d < 0 || (d > 0 && (!df || !df->isDir()))) { *err = "no such directory: /" + dir.toString(); return false; }
    QVector<Item> todo;
    QStringList names;
    for (const Item &it : items) {
        if (it.path.isRoot() || it.path.parent() == dir) continue;            // already there
        const QString n = it.path.name();
        if (fs->find(dir.child(n).parts) >= 0 || names.contains(n)) {
            *err = QString("%1 already has %2").arg(dir.isRoot() ? QString("the root") : "/" + dir.toString(), UniFlex::printable(n));
            return false;
        }
        names << n;
        todo << it;
    }
    if (todo.isEmpty()) return true;
    const bool done = m_doc.disc().transact([&](QString *e) {
        dw::fs::Volume *v = m_doc.disc().volume(0);
        if (!v) { *e = "no volume"; return false; }
        for (const Item &it : std::as_const(todo))
            if (!v->rename(it.path, dir.child(it.path.name()), e)) { *e = UniFlex::printable(it.path.name()) + ": " + *e; return false; }
        return true;
    }, err);
    refresh();
    if (done) *moved = todo.size();
    return done;
}

void MainWindow::addFilesDialog() {
    if (!hasDisc()) return;
    const QStringList p = QFileDialog::getOpenFileNames(this, "Add files", AppSettings().value("addDir").toString());
    if (p.isEmpty()) return;
    AppSettings().setValue("addDir", QFileInfo(p.first()).absolutePath());
    importPaths(p);
}

void MainWindow::droppedOnDisc(dw::ui::VolumePane *, QTreeWidgetItem *target, const QStringList &paths) {
    const QStringList p = paths;
    const dw::fs::Path dir = importTarget(target);                         // the directory dropped on (UniFLEX)
    QTimer::singleShot(0, this, [this, p, dir] { importPaths(p, dir); });  // no dialogs inside the drop handler
}

// Edit > Paste: this program's own copy, retro-files JSON, or a file manager's files.
void MainWindow::paste() {
    if (!hasDisc()) return;
    if (!writable(0)) { message("Paste", "The disc is read-only: " + readOnlyReason(0)); return; }
    PasteTo to;
    to.copied = [this](const QVector<dw::TransferItem> &items) { importItems(0, importTarget(), items); };
    to.retroFiles = [this](const QByteArray &json) { importJson(json); };
    to.paths = [this](const QStringList &paths) { importPaths(paths); };
    if (!pasteClipboard(to)) showMessage("Nothing to paste: copy some files first (here, in another window, or in a file manager).");
}

// ------------------------------------------------------------------------------------------- changing files

void MainWindow::renameSelected() {
    const QVector<Item> items = selectedFiles();
    if (items.size() != 1) return;
    bool ok = false;
    const QString shown = hasUniflex() ? UniFlex::printable(items[0].path.name()) : items[0].path.name();
    const QString rule = hasUniflex() ? "up to 14 characters, case kept" : "up to 8 characters, a dot, up to 3";
    const QString n = QInputDialog::getText(this, "Rename", QString("New name for %1 (%2):").arg(shown, rule),
                                            QLineEdit::Normal, items[0].path.name(), &ok);
    if (!ok || n.trimmed().isEmpty()) return;
    QString err;
    if (!renameFile(items[0], n.trimmed(), &err)) message("Rename", err);
}

bool MainWindow::renameFile(const Item &item, const QString &newName, QString *err) {
    if (!writable(item.mount)) { *err = "read-only: " + readOnlyReason(item.mount); return false; }
    const bool done = m_doc.disc().transact([&](QString *e) {
        dw::fs::Volume *v = m_doc.disc().volume(item.mount);
        return v && v->rename(item.path, item.path.parent().child(newName), e);   // in its own directory
    }, err);
    refresh();
    return done;
}

void MainWindow::newDirectory() {
    if (!hasUniflex()) { showMessage("A FLEX disc has one directory."); return; }
    bool ok = false;
    const QString n = QInputDialog::getText(this, "New directory", "Name (up to 14 characters, case kept):", QLineEdit::Normal, QString(), &ok);
    if (!ok || n.trimmed().isEmpty()) return;
    QString err;
    if (!makeDirectory(importTarget(), n.trimmed(), &err)) message("New directory", err);
}

bool MainWindow::makeDirectory(const dw::fs::Path &dir, const QString &name, QString *err) {
    if (!writable(0)) { *err = "read-only: " + readOnlyReason(0); return false; }
    const bool done = m_doc.disc().transact([&](QString *e) {
        dw::fs::Volume *v = m_doc.disc().volume(0);
        return v && v->mkdir(dir, name, e);
    }, err);
    refresh();
    updateUi();
    return done;
}
