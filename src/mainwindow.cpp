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
#include <diskwrangler/app/clock.h>
#include <diskwrangler/ui/buttonbar.h>
#include <diskwrangler/ui/dragoutmime.h>
#include <diskwrangler/ui/licences.h>
#include <diskwrangler/ui/treecolumns.h>
#include <diskwrangler/ui/uihelpers.h>
#include <diskwrangler/xfer/mime.h>
#include <diskwrangler/xfer/hostread.h>
#include <diskwrangler/xfer/retrofiles.h>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDataStream>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDrag>
#include <QDragMoveEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QVBoxLayout>

// ================================================================================================ the pane

FlexPane::FlexPane(QWidget *parent) : dw::ui::VolumePane(parent) {
    setAcceptDrops(true);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDropIndicatorShown(true);
}

QMimeData *FlexPane::makeMime(const QList<QTreeWidgetItem *> &rows) const {
    MainWindow *win = MainWindow::byId(sourceWindow());
    if (!win || !win->hasDisc()) return nullptr;
    QVector<dw::ui::DiscWindow::Item> items;
    for (QTreeWidgetItem *it : rows) {
        const dw::ui::PaneRow r = rowOf(it);
        if (r.isFile() || (!r.root && win->hasUniflex())) items << dw::ui::DiscWindow::Item(r.mount, r.path);
        else if (r.root && win->hasFlex())
            for (const Flex::File &f : win->document()->disk()->files()) items << dw::ui::DiscWindow::Item(r.mount, dw::fs::Path({f.name}));
        else if (r.root)                         // a UniFLEX disc's root: everything in it
            for (int k : win->document()->uniflex()->root().kids)
                items << dw::ui::DiscWindow::Item(r.mount, dw::fs::Path({win->document()->uniflex()->nodes()[k].name}));
    }
    if (items.isEmpty()) return nullptr;
    QPointer<MainWindow> pw = win;
    dw::DragOutMime::Exporter exporter = [pw, items](QVector<dw::TransferItem> *out, QString *err) {
        if (!pw) { *err = "the disc's window was closed during the drag"; return false; }
        return pw->exportItems(items, out, err);
    };
    auto *m = new dw::DragOutMime(exporter, win->dragSpec());
    m->setData(DW_MIME_ITEMS, MainWindow::itemsPayload(sourceWindow(), items));   // a drop on a window of this program
    m->setData(DW_MIME_SOURCE, sourceTag());
    return m;
}

void FlexPane::startDrag(Qt::DropActions) {
    QMimeData *data = makeMime(selectedItems());
    if (!data) return;
    auto *drag = new QDrag(this);
    drag->setMimeData(data);
    if (QTreeWidgetItem *first = currentItem()) {
        QRect r = visualItemRect(first).intersected(viewport()->rect());
        if (r.isValid()) {
            r.setWidth(qMin(r.width(), columnWidth(0)));
            drag->setPixmap(viewport()->grab(r));
            drag->setHotSpot(viewport()->mapFromGlobal(QCursor::pos()) - r.topLeft());
        }
    }
    execDragOut(drag);       // copy only; never deleted here: on X11 the target fetches the files after exec() returns
}

// A window with no disc opens dropped images; one with a disc that can be written imports what is dropped on it
// (files, retro-files JSON from another program, items from another window), and a UniFLEX tree takes its own items
// too (moved to the directory dropped on); a read-only disc takes nothing.
dw::ui::VolumePane::DropRules FlexPane::dropRules() const {
    DropRules r;
    MainWindow *win = MainWindow::byId(sourceWindow());
    r.filesOnly = win && !win->hasDisc();
    r.take = win && (!win->hasDisc() || win->writable(0));
    r.fromItself = win && win->hasUniflex();
    return r;
}

// While a drag is over the pane, the folder the drop will land in is the current row (as Acorn Disk Wrangler shows it):
// the folder under the pointer, a file's folder, the root below the rows; on a FLEX disc, its one directory, the root.
void FlexPane::dragMoveEvent(QDragMoveEvent *e) {
    dw::ui::VolumePane::dragMoveEvent(e);
    if (!e->isAccepted()) return;
    MainWindow *win = MainWindow::byId(sourceWindow());
    if (!win || !win->hasDisc()) return;         // an empty window opens what is dropped: no folder to show
    QTreeWidgetItem *target = topLevelItem(0);
    if (QTreeWidgetItem *it = win->hasUniflex() ? itemAt(dropPos(e)) : nullptr)
        target = rowOf(it).isFile() && it->parent() ? it->parent() : it;
    if (target && target != currentItem()) setCurrentItem(target);
}

// ================================================================================================ the window

MainWindow *MainWindow::byId(quint64 id) { return qobject_cast<MainWindow *>(DiscWindow::byId(id)); }

dw::app::AppInfo MainWindow::appInfo() const { return Flex::appInfo(QApplication::applicationVersion()); }

dw::ui::DiscWindow::ActionSpec MainWindow::actionSpec(Act a) const {
    auto key = [](QKeySequence::StandardKey k) { return QList<QKeySequence>{QKeySequence(k)}; };
    switch (a) {
    case Act::NewWindow: return {"New &window", {QKeySequence("Ctrl+Shift+N")}, QString(), QString()};
    case Act::NewImage: return {"&New disc image...", key(QKeySequence::New), QString(), QString()};
    case Act::Open: return {"&Open...", key(QKeySequence::Open), QString(), QString()};
    case Act::Save: return {"&Save", key(QKeySequence::Save), QString(), QString()};
    case Act::SaveAs: return {"Save &as...", {QKeySequence("Ctrl+Shift+S")}, QString(), QString()};
    case Act::Revert: return {"&Revert", {}, QString(), QString()};
    case Act::Close: return {"&Close", key(QKeySequence::Close), QString(), QString()};
    case Act::Quit: return {"&Quit", key(QKeySequence::Quit), QString(), QString()};
    case Act::View: return {"&View (text / hex)", {QKeySequence("F3")}, "View", QString()};
    case Act::Extract: return {"E&xtract to folder...", {QKeySequence("Ctrl+E")}, "Extract", QString()};
    case Act::AddFiles: return {"&Add files...", {QKeySequence("Ctrl+Shift+F")}, "Add files", QString()};
    case Act::Copy: return {"&Copy", QKeySequence::keyBindings(QKeySequence::Copy), QString(), QString()};
    case Act::Paste: return {"&Paste", QKeySequence::keyBindings(QKeySequence::Paste), QString(), QString()};
    case Act::Rename: return {"Re&name...", {QKeySequence("F2")}, "Rename", QString()};
    case Act::Properties: return {"P&roperties...", {QKeySequence("Alt+Return")}, "Properties", QString()};
    case Act::Delete: return {"&Delete", dw::deleteKeys(), "Delete", QString()};
    case Act::Undelete: return {"&Undelete...", {}, QString(), "Restore the deleted file chosen (View > Show deleted files)"};
    case Act::ShowDeleted: return {"Show &deleted files", {}, QString(),
                                   "List the deleted files the directory still holds, greyed, and whether each can be undeleted"};
    case Act::NewDirectory: return {"New &directory...", {QKeySequence("F7")}, "New dir",
                                    "New directory - on UniFLEX discs; a FLEX disc has one directory"};
    case Act::DiscMap: return {"Disc &map...", {}, QString(), "What every sector of the disc holds"};
    case Act::ClearUnused: return {"Clear &unused space...", {}, QString(),
                                   "Fill the sectors no file uses, and erase what deleted files left in the directory"};
    default: return {};                // no Add folder: FLEX has no folders, and a UniFLEX folder is made, then filled
    }
}

dw::ui::PaneLayout MainWindow::paneLayout(const QString &group) const {
    dw::ui::PaneLayout l;
    if (group == "uniflex") {                    // the tree: the root open, owner's and others' access as UniFLEX shows it
        l.columns = {{"Name", "", false}, {"Access", "rwxrwxs", false}, {"Owner", "65535", true}, {"Links", "255", true},
                     {"Size", "16777216", true}, {"Modified", "1984-12-31 23:59", false}, {"Fdn", "65535", true}};
        l.expand = dw::ui::PaneLayout::ExpandRoots;
        return l;
    }
    l.columns = {{"Name", "", false}, {"Attr", "WDRC", false}, {"Size", "1048576", true},
                 {"Sectors", "00000", true}, {"Type", "Random", false}, {"Date", "1984-12-31", false}};
    l.expand = dw::ui::PaneLayout::ExpandAll;
    l.reselectFolders = false;
    return l;
}

dw::ui::VolumePane *MainWindow::createPane(const QString &group) {
    auto *t = new FlexPane;
    t->setDragSource(id(), group == "uniflex" ? 1 : 0);
    return t;
}

QList<QAction *> MainWindow::contextActions() const {     // the Edit menu's order
    return {action(Act::View), action(Act::Extract), nullptr, action(Act::AddFiles), action(Act::NewDirectory), nullptr, action(Act::Copy), action(Act::Paste),
            nullptr, action(Act::Rename), action(Act::Properties), action(Act::Delete), action(Act::Undelete)};
}

MainWindow::MainWindow(QWidget *parent) : DiscWindow(parent) {
    setupKit();
    resize(820, 560);

    // The menus, the context menu and the button bar keep the family's order (CP/M Disk Wrangler's, which this follows).
    QMenu *file = menuBar()->addMenu("&File");
    file->addActions({action(Act::NewWindow), action(Act::NewImage), action(Act::Open)});
    file->addSeparator();
    file->addActions({action(Act::Save), action(Act::SaveAs), action(Act::Revert)});
    file->addSeparator();
    AppSettings::addMenuItem(file, this);
    if (AppSettings::offered()) file->addSeparator();
    file->addActions({action(Act::Close), action(Act::Quit)});

    QMenu *edit = menuBar()->addMenu("&Edit");
    edit->addActions({action(Act::View), action(Act::Extract)});
    edit->addSeparator();
    edit->addActions({action(Act::AddFiles), action(Act::NewDirectory)});
    edit->addSeparator();
    edit->addActions({action(Act::Copy), action(Act::Paste)});
    edit->addSeparator();
    edit->addActions({action(Act::Rename), action(Act::Properties), action(Act::Delete), action(Act::Undelete)});
    edit->addSeparator();
    m_actLabel = edit->addAction("Volume &name...", this, [this] { editVolume(0, "label"); });

    QMenu *view = menuBar()->addMenu("&View");          // (core v1.8.0: the three programs' View menus are the same)
    view->addAction(action(Act::ShowDeleted));

    QMenu *tools = menuBar()->addMenu("&Tools");
    m_actCheck = tools->addAction("&Check disc", this, &MainWindow::checkDisc);
    m_actCheck->setShortcut(QKeySequence("Ctrl+K"));
    tools->addActions({action(Act::DiscMap), action(Act::ClearUnused)});
    m_actInfo = tools->addAction("Disc &information", this, &MainWindow::discInfo);
    m_actInfo->setShortcut(QKeySequence("Ctrl+I"));
    tools->addSeparator();
    m_actBoot = tools->addAction("Copy &boot loader from...", this, &MainWindow::copyBootLoaderDialog);
    m_actLink = tools->addAction("&Link boot loader to file", this, &MainWindow::linkBootLoaderSelected);
    tools->addSeparator();
    m_optBackup = tools->addAction("Keep a .bak copy when saving");
    m_optBackup->setCheckable(true);
    m_optBackup->setChecked(AppSettings().value("backup", true).toBool());
    connect(m_optBackup, &QAction::toggled, [](bool on) { AppSettings().setValue("backup", on); });

    QMenu *help = menuBar()->addMenu("&Help");
    help->addAction("&About FLEX Disk Wrangler...", this, &MainWindow::about);
    help->addAction("About &Qt...", qApp, &QApplication::aboutQt);
    help->addAction("&Licences...", this, [this] { showLicences(this); });

    ButtonBar::makeButtonBar(addToolBar("Main"), {action(Act::View), action(Act::Extract), action(Act::AddFiles), action(Act::NewDirectory), action(Act::Rename),
                                                  action(Act::Properties), action(Act::Delete)});
    const auto paneList = panes();
    for (dw::ui::VolumePane *p : paneList) {
        connect(p, &FlexPane::dragOutFinished, this, [this](int files, int, const QStringList &errors) {
            if (!errors.isEmpty()) message("Drag", errors.join("\n"));
            else showMessage(QString("Copied %1 file%2 out of the disc.").arg(files).arg(files == 1 ? "" : "s"));
        });
        connect(p, &FlexPane::retroFilesDropped, this, [this](const QByteArray &json, QTreeWidgetItem *target) {
            const dw::fs::Path dir = dropTarget(target);
            QTimer::singleShot(0, this, [this, json, dir] { importJson(json, dir); });   // no dialogs inside the drop handler
        });
        connect(p, &FlexPane::internalDrop, this, [this](const QByteArray &payload, QTreeWidgetItem *target) {
            quint64 from = 0;
            QVector<Item> items;
            if (!readItemsPayload(payload, &from, &items)) return;
            const dw::fs::Path dir = dropTarget(target);
            QTimer::singleShot(0, this, [this, from, items, dir] { dropItems(from, items, dir); });
        });
        connect(p, &FlexPane::dragOutNothing, this, [this] {
            showMessage("No files were copied out of the disc: the drop wasn't taken, or no file was asked for.");
        });
    }
    tabWidget()->tabBar()->hide();               // one pane at a time: FLEX's list or a UniFLEX tree
    refresh();
}

MainWindow::~MainWindow() = default;

dw::DragSpec MainWindow::dragSpec() const {
    dw::DragSpec s;
    s.policy = std::make_shared<Flex::HostPolicy>();
    s.filesystem = hasUniflex() ? "uniflex" : "flex";
    s.generator = "FLEX Disk Wrangler";
    s.imageName = QFileInfo(m_doc.path()).fileName();
    s.tempPrefix = dw::xfer::dragDirPrefix("flexdiskwrangler");
    return s;
}

// ------------------------------------------------------------------------------------------- opening

void MainWindow::openDialog() {
    const QString p = QFileDialog::getOpenFileName(this, "Open a FLEX or UniFLEX disc image", AppSettings().value("lastDir").toString(),
                                                   "FLEX and UniFLEX disc images (" + dw::anyCase("*.dsk *.flx *.img *.imd *.td0") + ");;All files (*)");
    if (p.isEmpty()) return;
    AppSettings().setValue("lastDir", QFileInfo(p).absolutePath());
    openInWindow(p);
}

bool MainWindow::detectImage(const QString &path, int, dw::fs::Verdict *verdict) {
    QString err;
    if (!m_doc.load(path, &err)) { message("Open", QString("%1:\n%2").arg(path, err)); return false; }
    m_notFlex.clear();
    *verdict = Flex::verdict(m_doc.container(), path);
    return true;
}

bool MainWindow::openDocument(const QString &path, const dw::fs::Verdict &, const dw::fs::Candidate *pick, int) {
    QString why;
    if (!pick) why = "it isn't a FLEX disc, or a UniFLEX one: no System Information Record of either that fits the file";
    else if (!pick->supported) why = "it is " + pick->description + ", which FLEX Disk Wrangler can't open";
    else {
        QString err;
        const bool ok = pick->fsId == "uniflex" ? m_doc.attach(std::any_cast<UniFlex::ProbeResult>(pick->data), &err)
                                                : m_doc.attach(std::any_cast<Flex::ProbeResult>(pick->data), &err);
        if (ok) return true;
        why = err;
    }
    m_notFlex = why;
    openStopped();
    NotOpened m;
    m.title = "Open";
    m.text = QString("%1\n\nNot read as FLEX: %2.").arg(QFileInfo(path).fileName(), why);
    m.warning = true;
    showNotOpened(path, m);
    return false;
}

void MainWindow::openStopped() {
    m_doc.detach();
    refresh();
}

void MainWindow::afterOpen(const QString &) { refresh(); }

// ------------------------------------------------------------------------------------------- saving

bool MainWindow::keepBackup() const { return m_optBackup->isChecked(); }

// A raw image is saved as raw only (it doesn't say how its sectors lie on the disc). A disc in an ImageDisk, DSK or
// TeleDisk file can go into any of them or raw, as CP/M Disk Wrangler offers: the filter chosen decides the kind, never
// the name typed, and the dialog starts on the image's own kind (TeleDisk: ImageDisk).
bool MainWindow::askSaveAs(QString *path, dw::device::Kind *kind) {
    const QString raw = "Raw FLEX image (" + dw::anyCase("*.dsk *.flx *.img") + ")";
    const QString imd = "ImageDisk (*.imd)", edsk = "Extended DSK image (*.dsk)", sdsk = "Standard DSK image (*.dsk)";
    const QFileInfo fi(m_doc.path());
    const dw::device::Kind own = m_doc.container().kind();
    QString filter = raw, filters = raw;
    QString name = fi.completeBaseName() + "-copy." + fi.suffix();
    if (own != dw::device::Kind::Raw) {
        filters = imd + ";;" + edsk + ";;" + sdsk + ";;" + raw;
        filter = own == dw::device::Kind::Dsk ? sdsk : own == dw::device::Kind::Edsk ? edsk : imd;
        if (own == dw::device::Kind::Td0) name = fi.completeBaseName() + ".imd";
    }
    const QString p = QFileDialog::getSaveFileName(this, "Save as", fi.absolutePath() + "/" + name, filters, &filter);
    if (p.isEmpty()) return false;
    *path = p;
    *kind = filter == imd ? dw::device::Kind::Imd : filter == edsk ? dw::device::Kind::Edsk : filter == sdsk ? dw::device::Kind::Dsk
                                                                                                   : dw::device::Kind::Raw;
    return true;
}

bool MainWindow::afterSaveAs(const QString &, QString *err) {
    if (m_doc.uniflex()) return m_doc.uniflex()->reload(err);
    return !m_doc.disk() || m_doc.disk()->reload(err);
}

// ------------------------------------------------------------------------------------------- the list

QString MainWindow::rootLabel(int) const {
    const QString title = m_doc.disk() ? m_doc.disk()->sir().labelText() : m_doc.uniflex() ? m_doc.uniflex()->sir().packNameText() : QString();
    return dw::rootLabel(QFileInfo(m_doc.path()).fileName(), title);
}

void MainWindow::decorateRow(QTreeWidgetItem *it, int, const dw::fs::Path &, const dw::fs::Entry *e) const {
    if (!e) return;
    if (hasUniflex()) { decorateUniflexRow(it, *e); return; }
    it->setText(0, e->name);
    QString attr;
    if (e->attrs.value("write").toBool()) attr += 'W';
    if (e->attrs.value("delete").toBool()) attr += 'D';
    if (e->attrs.value("read").toBool()) attr += 'R';
    if (e->attrs.value("catalog").toBool()) attr += 'C';
    it->setText(1, attr);
    dw::setNumCell(it, 2, QString::number(e->size));
    dw::setNumCell(it, 3, QString::number(e->attrs.value("sectors").toInt()));
    it->setText(4, e->attrs.value("random").toBool() ? "Random" : QString());
    if (e->modified.isValid()) it->setText(5, e->modified.date().toString("yyyy-MM-dd"));
    if (!e->problem.isEmpty()) {
        it->setToolTip(0, e->problem);
        it->setForeground(0, QColor(0xb00000));
    }
}

void MainWindow::updateActions() {
    DiscWindow::updateActions();
    if (!m_actCheck) return;                            // the constructor hasn't made them all yet
    m_actCheck->setEnabled(hasDisc());
    m_actInfo->setEnabled(hasDisc());
    m_actLabel->setEnabled(hasDisc() && writable(0));
    if (QAction *nd = action(Act::NewDirectory)) nd->setEnabled(hasUniflex() && writable(0));
    m_actBoot->setEnabled(hasFlex() && writable(0));
    const QVector<dw::ui::PaneRow> rows = selectedRows();
    m_actLink->setEnabled(hasFlex() && writable(0) && rows.size() == 1 && rows.first().isFile());
}

QStringList MainWindow::statusVariants() const {
    if (!hasDisc()) {
        if (m_doc.isOpen() && !m_notFlex.isEmpty())
            return {"Not read as FLEX: " + m_notFlex + ". Drop another image here to open it.", "Not read as FLEX"};
        return {"Open a FLEX or UniFLEX disc image (File > Open), or drop one here.", "Open or drop a disc image."};
    }
    if (const UniFlex::Fs *fs = m_doc.uniflex()) {
        const UniFlex::Sir &s = fs->sir();
        const QString files = QString("%1 file%2 in %3 director%4").arg(fs->fileCount()).arg(fs->fileCount() == 1 ? "" : "s")
                                  .arg(fs->dirCount() + 1).arg(fs->dirCount() == 0 ? "y" : "ies");
        const QString fr = dw::fmtBytes(s.freeBlocks * UniFlex::BlockSize, dw::SmallSizes::AsBytes);
        const QString shape = QString("UniFLEX, %1 blocks").arg(s.volumeBlocks());
        QString longTail, shortTail;
        if (!writable(0)) { longTail = "  -  read-only: " + readOnlyReason(0); shortTail = "  -  read-only"; }
        return {QString("%1 - %2, %3 free").arg(shape, files, fr) + longTail, QString("%1 - %2, %3 free").arg(shape, files, fr) + shortTail,
                QString("%1, %2 free").arg(files, fr) + shortTail};
    }
    const Flex::Disk &d = *m_doc.disk();
    const int n = d.files().size();
    const QString files = QString("%1 file%2").arg(n).arg(n == 1 ? "" : "s");
    const QString fr = dw::fmtBytes(qint64(d.sir().freeCount) * Flex::DataBytes, dw::SmallSizes::AsBytes);
    QString shape = QString("FLEX, %1 tracks of %2 sectors").arg(d.tracks()).arg(d.sectorsPerTrack());
    if (d.shortTrack0()) shape += QString(" (track 0: %1)").arg(d.track0Sectors());
    QString longTail, shortTail;
    if (!writable(0)) { longTail = "  -  read-only: " + readOnlyReason(0); shortTail = "  -  read-only"; }
    return {QString("%1 - %2, %3 free (%4 sectors)").arg(shape, files, fr).arg(d.sir().freeCount) + longTail,
            QString("%1 - %2, %3 free").arg(shape, files, fr) + shortTail,
            QString("%1, %2 free").arg(files, fr) + shortTail};
}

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

// Edit > Volume name: the name (up to 8 characters; the 3 bytes after it, a formatter's tag, are kept) and the number.
bool MainWindow::volumeEditor(int, const QString &, VolumeEdit *edit) {
    if (autoAnswer) return false;
    if (hasUniflex()) return uniflexVolume(edit);
    if (!hasFlex()) return false;
    const Flex::Sir &s = m_doc.disk()->sir();
    QDialog d(this);
    d.setWindowTitle("Volume name");
    auto *fl = new QFormLayout;
    auto *name = new QLineEdit(s.labelText());
    name->setMaxLength(Flex::VolumeNameLength);
    auto *number = new QSpinBox;
    number->setRange(0, 65535);
    number->setValue(s.volumeNumber);
    fl->addRow("Volume name", name);
    fl->addRow("Volume number", number);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *lay = new QVBoxLayout(&d);
    lay->addLayout(fl);
    lay->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return false;
    edit->values = {{"label", name->text()}, {"number", number->value()}};
    edit->title = "Volume name";
    return true;
}

// The Disc information box's container line: the kind of file and its size; for an ImageDisk, DSK or TeleDisk file the
// disc it records (cylinders, sides, sectors a side, and cylinder 0's own shape).
static QString containerLine(const dw::device::Container &c) {
    QString l = QString("<b>Container:</b> %1, %2 bytes").arg(dw::device::kindName(c.kind())).arg(QFileInfo(c.path()).size());
    dw::device::RawLayout sl;
    if (c.kind() != dw::device::Kind::Raw && c.storedLayout(&sl)) {
        l += QString("; %1 cylinders, %2 side%3, %4 sectors of %5 bytes a side").arg(sl.cyls).arg(sl.heads).arg(sl.heads == 1 ? "" : "s")
                 .arg(sl.sectrk).arg(sl.seclen);
        if (sl.t0sectrk) {
            const dw::device::Track *t = c.track(0, 0);
            const bool fm = t && t->mode >= 0 && t->mode <= 2;
            l += QString(" (cylinder 0: %1 of %2%3)").arg(sl.t0sectrk).arg(sl.t0seclen).arg(fm ? ", single density" : "");
        }
    }
    return l;
}

void MainWindow::discInfo() {
    if (!hasDisc()) return;
    if (hasUniflex()) { uniflexInfo(); return; }
    const Flex::Disk &d = *m_doc.disk();
    const Flex::Sir &s = d.sir();
    QStringList l;
    l << "<h3>" + QFileInfo(m_doc.path()).fileName().toHtmlEscaped() + "</h3>";
    l << containerLine(m_doc.container());
    l << QString("<b>Geometry (from the SIR):</b> %1 tracks (0-%2) of %3 sectors of 256 bytes").arg(d.tracks()).arg(s.lastTrack).arg(s.sectors);
    if (d.shortTrack0())
        l << QString("<b>Track 0:</b> %1 sectors, %2 (a double-density disc's single-density track 0)").arg(d.track0Sectors())
                 .arg(m_doc.container().kind() == dw::device::Kind::Raw ? "stored at its own size" : "fewer than the other tracks");
    l << QString("<b>Volume:</b> \"%1\", number %2")
             .arg(s.labelText().toHtmlEscaped(), QString::number(s.volumeNumber));
    l << QString("<b>Made:</b> %1").arg(s.date().isValid() ? s.date().toString("d MMMM yyyy") : QString("no date"));
    l << QString("<b>Free:</b> %1 sectors, the free chain from %2 to %3").arg(s.freeCount).arg(s.firstFree.toString(), s.lastFree.toString());
    l << QString("<b>Directory:</b> %1 sectors, %2 files, %3 deleted entries, %4 free slots")
             .arg(d.dirSectors().size()).arg(d.files().size()).arg(d.deletedEntries()).arg(d.freeSlots());
    QString boot = "none (the disc doesn't start FLEX)";
    if (d.hasLoader()) {
        const Flex::TS link = d.bootLink();
        QString to;
        for (const Flex::File &f : d.files()) if (f.start == link) to = f.name;
        boot = link.isNull() ? QString("a loader, not linked")
             : to.isEmpty() ? QString("a loader, linked to %1, where no file starts").arg(link.toString())
                            : QString("a loader, linked to %1 (%2)").arg(to.toHtmlEscaped(), link.toString());
    }
    l << "<b>Boot loader:</b> " + boot;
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

void MainWindow::about() {
    QMessageBox::about(this, "About FLEX Disk Wrangler",
                       "<b>FLEX Disk Wrangler</b><br>Version " + QApplication::applicationVersion().toHtmlEscaped() +
                           "<br><br>Work with disc images of TSC FLEX, the disc operating system of 6800 and 6809 computers: "
                           "list, view, copy out, add, rename, protect and delete their files, make new discs, and check "
                           "their directories and free chains, changing them as FLEX itself does. Read the discs of TSC's "
                           "UniFLEX too: their directory trees, files and free lists. "
                           "Exchanges files with the other Disk Wranglers and other programs by drag and drop (retro-files format).<br><br>"
                           "Copyright &copy; 2026 Daniel Jameson.<br>Licensed under the GNU General Public License v3 or later.<br><br>"
                           "Uses Qt under the LGPL v3. Help &gt; Licences shows the full licence texts and notices, including those of "
                           "the libraries distributed with it.<br><br>" +
                           AppSettings::where().toHtmlEscaped());
}

// ------------------------------------------------------------------------------------------- new discs

// File > New disc image: a shape of the sample discs, the volume name and number, and a boot loader copied from a disc
// the user has (none: the disc reads and writes under FLEX but doesn't start it). FLEX's own loaders are TSC's code,
// so the program carries none.
void MainWindow::newImageDialog() {
    AppSettings st;
    QDialog d(this);
    d.setWindowTitle("New disc image");
    auto *fl = new QFormLayout;
    auto *shape = new QComboBox;
    const QVector<dw::fs::Preset> ps = Flex::presets();
    for (const dw::fs::Preset &p : ps) shape->addItem(p.name, p.id);
    const int was = shape->findData(st.value("newPreset", "flex-40x10").toString());
    if (was >= 0) shape->setCurrentIndex(was);
    auto *name = new QLineEdit;
    name->setMaxLength(Flex::VolumeNameLength);
    auto *number = new QSpinBox;
    number->setRange(0, 65535);
    auto *boot = new QLineEdit(st.value("bootSource").toString());
    boot->setPlaceholderText("none");
    auto *browse = new QPushButton("Browse...");
    auto *bootRow = new QHBoxLayout;
    bootRow->addWidget(boot);
    bootRow->addWidget(browse);
    connect(browse, &QPushButton::clicked, &d, [&] {
        const QString p = QFileDialog::getOpenFileName(&d, "Copy the boot loader from a FLEX disc image", QFileInfo(boot->text()).absolutePath(),
                                                       "FLEX disc images (" + dw::anyCase("*.dsk *.flx *.img *.imd *.td0") + ");;All files (*)");
        if (!p.isEmpty()) boot->setText(p);
    });
    fl->addRow("Shape", shape);
    fl->addRow("Volume name", name);
    fl->addRow("Volume number", number);
    fl->addRow("Boot loader from", bootRow);
    auto *note = new QLabel;
    note->setWordWrap(true);
    // the fields follow the shape: a FLEX disc's volume name and number and boot loader, a UniFLEX disc's pack name and
    // file system number (and no loader: UniFLEX's bootstrap is TSC's code too, and a new disc has none)
    const auto follow = [=] {
        const dw::fs::Preset *pr = Flex::findPreset(shape->currentData().toString());
        const bool uf = pr && pr->fsId == "uniflex";
        name->setMaxLength(uf ? UniFlex::NameLength : Flex::VolumeNameLength);
        if (auto *l = qobject_cast<QLabel *>(fl->labelForField(name))) l->setText(uf ? "Pack name" : "Volume name");
        if (auto *l = qobject_cast<QLabel *>(fl->labelForField(number))) l->setText(uf ? "File system number" : "Volume number");
        boot->setEnabled(!uf);
        browse->setEnabled(!uf);
        note->setText(uf ? "Laid out as TSC's UniFLEX formatter lays a disc out: a 33rd of the disc for fdns, the root and "
                           "/.badblocks, no swap space. Block 0, where the formatter puts UniFLEX's bootstrap, is left empty."
                         : "Laid out as FLEX's NEWDISK lays a disc out. FLEX's boot loader is TSC's code, so it is copied "
                           "from a FLEX disc you have (track 0, sectors 1 and 2); without one the disc works under FLEX but "
                           "doesn't start it. Link the loader once FLEX.SYS is on the disc (Tools > Link boot loader to file).");
    };
    connect(shape, QOverload<int>::of(&QComboBox::currentIndexChanged), &d, follow);
    follow();
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *lay = new QVBoxLayout(&d);
    lay->addLayout(fl);
    lay->addWidget(note);
    lay->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;
    const QString id = shape->currentData().toString();
    st.setValue("newPreset", id);
    st.setValue("bootSource", boot->text().trimmed());
    const dw::fs::Preset *chosen = Flex::findPreset(id);
    const bool uf = chosen && chosen->fsId == "uniflex";
    const QString base = name->text().trimmed().isEmpty() ? QString(uf ? "uniflex" : "flex") : name->text().trimmed().toLower();
    // the kind of file comes from the filter chosen, never the name typed (as Save As); raw first, as before
    const QString raw = (uf ? "Raw UniFLEX image (" : "Raw FLEX image (") + dw::anyCase("*.dsk *.flx *.img") + ")";
    const QString imd = "ImageDisk (*.imd)", edsk = "Extended DSK image (*.dsk)", sdsk = "Standard DSK image (*.dsk)";
    QStringList filters{raw};
    if (chosen && chosen->containers.contains("imd")) filters << imd;
    if (chosen && chosen->containers.contains("edsk")) filters << edsk;
    if (chosen && chosen->containers.contains("dsk")) filters << sdsk;
    QString filter = raw;
    QString p = QFileDialog::getSaveFileName(this, "New disc image",
                                             st.value("lastDir").toString() + "/" + base + ".dsk",
                                             filters.join(";;"), &filter);
    if (p.isEmpty()) return;
    p = withExtension("New disc image", p, filter == imd ? "imd" : "dsk");
    if (p.isEmpty()) return;
    st.setValue("lastDir", QFileInfo(p).absolutePath());
    const dw::device::Kind kind = filter == imd ? dw::device::Kind::Imd : filter == edsk ? dw::device::Kind::Edsk
                                : filter == sdsk ? dw::device::Kind::Dsk : dw::device::Kind::Raw;
    QString err;
    if (!newImage(p, id, name->text(), number->value(), uf ? QString() : boot->text().trimmed(), &err, kind)) message("New disc image", err);
}

bool MainWindow::newImage(const QString &path, const QString &presetId, const QString &name, int number, const QString &bootSource, QString *err,
                          dw::device::Kind kind) {
    const dw::fs::Preset *p = Flex::findPreset(presetId);
    if (!p) { *err = "no such shape: " + presetId; return false; }
    QByteArray boot;
    if (!bootSource.isEmpty() && !Flex::readBootLoader(bootSource, &boot, err)) return false;
    if (!Flex::createBlank(path, *p, name, number, dw::now().date(), boot, err, kind)) return false;
    MainWindow *w = m_doc.isOpen() ? static_cast<MainWindow *>(createWindow()) : this;
    if (!w->openFile(path)) { *err = path + " was made but couldn't be opened"; return false; }
    const QString loader = p->fsId == "uniflex" ? QString() : boot.isEmpty() ? QString(", no boot loader") : ", with the boot loader of " + QFileInfo(bootSource).fileName();
    w->showMessage(QString("Made %1: %2%3.").arg(QFileInfo(path).fileName(), p->name, loader));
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

// ------------------------------------------------------------------------------------------- the boot loader

void MainWindow::copyBootLoaderDialog() {
    AppSettings st;
    const QString p = QFileDialog::getOpenFileName(this, "Copy the boot loader from a FLEX disc image", st.value("bootSource").toString(),
                                                   "FLEX disc images (" + dw::anyCase("*.dsk *.flx *.img *.imd *.td0") + ");;All files (*)");
    if (p.isEmpty()) return;
    st.setValue("bootSource", p);
    QString done, err;
    if (!copyBootLoader(p, &done, &err)) message("Copy boot loader", err);
    else message("Copy boot loader", done, false);
}

bool MainWindow::copyBootLoader(const QString &image, QString *done, QString *err) {
    if (!hasFlex() || !writable(0)) { *err = "The disc is read-only: " + readOnlyReason(0); return false; }
    QByteArray boot;
    if (!Flex::readBootLoader(image, &boot, err)) return false;
    const int k = m_doc.disk()->indexOf("FLEX.SYS");
    const Flex::TS link = k >= 0 ? m_doc.disk()->files()[k].start : Flex::TS();
    const bool ok = m_doc.disc().transact([&](QString *e) { return m_doc.disk()->setBootSectors(boot, link, e); }, err);
    refresh();
    if (!ok) return false;
    *done = QString("The boot loader of %1 is copied in, ").arg(QFileInfo(image).fileName()) +
            (k >= 0 ? QString("linked to FLEX.SYS (%1).").arg(link.toString())
                    : QString("not linked: this disc has no FLEX.SYS. Add one, select it and use Tools > Link boot loader to file."));
    return true;
}

void MainWindow::linkBootLoaderSelected() {
    const QVector<Item> items = selectedFiles();
    if (items.size() != 1) return;
    QString err;
    if (!linkBootLoader(items[0], &err)) message("Link boot loader", err);
    else showMessage(QString("The boot loader starts %1 now.").arg(items[0].path.name()));
}

bool MainWindow::linkBootLoader(const Item &item, QString *err) {
    if (!hasFlex() || !writable(0)) { *err = "The disc is read-only: " + readOnlyReason(0); return false; }
    if (!m_doc.disk()->hasLoader()) { *err = "This disc has no boot loader to link: copy one in first (Tools > Copy boot loader from)."; return false; }
    const int k = m_doc.disk()->indexOf(item.path.name());
    if (k < 0) { *err = "no such file: " + item.path.name(); return false; }
    const Flex::TS to = m_doc.disk()->files()[k].start;
    const bool ok = m_doc.disc().transact([&](QString *e) { return m_doc.disk()->setBootLink(to, e); }, err);
    refresh();
    return ok;
}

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
