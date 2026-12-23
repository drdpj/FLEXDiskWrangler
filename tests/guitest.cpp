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
// guitest - FLEX Disk Wrangler's window on the kit: opening (a FLEX disc, a UniFLEX disc, an OS-9 disc it can't open,
// noise), the menus in the family's order, what is enabled, the rows and their cells, View with FLEX's and UniFLEX's
// text views, Extract (the files as stored, FLEX names in lower case, UniFLEX names as they are, dated), Copy,
// Properties and Disc information, the changes FLEX Disk Wrangler makes to a FLEX disc, and the disc map with Clear
// unused space (series map-flex).
//   guitest <dir made by flex_check.py make and uniflex_check.py make>        (QT_QPA_PLATFORM=offscreen)
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QDragMoveEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QMenuBar>
#include <QMimeData>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QTimeZone>
#include <QTreeWidget>
#include <cstdio>

#include <diskwrangler/app/appsettings.h>
#include <diskwrangler/ui/discmap.h>
#include <diskwrangler/xfer/mime.h>
#include "../src/mainwindow.h"
#include "../src/uniflexwrite.h"
#include "../src/viewer.h"

#include <diskwrangler/device/container.h>

using Act = dw::ui::DiscWindow::Act;

static int fails = 0;
#define CHECK(c, what) do { if (!(c)) { printf("  FAIL line %d: %s\n", __LINE__, qPrintable(QString(what))); ++fails; } \
                            else printf("  ok: %s\n", qPrintable(QString(what))); } while (0)

static QStringList menuTexts(QMenu *m) {
    QStringList l;
    for (QAction *a : m->actions()) l << (a->isSeparator() ? QString("|") : a->text());
    return l;
}

static QMenu *menu(MainWindow *w, const QString &title) {
    for (QAction *a : w->menuBar()->actions()) if (a->text() == title) return a->menu();
    return nullptr;
}

static QTreeWidgetItem *childNamed(QTreeWidgetItem *p, const QString &name) {
    for (int i = 0; p && i < p->childCount(); ++i) if (p->child(i)->text(0) == name) return p->child(i);
    return nullptr;
}

// The view menu's entries: one "Text" each, never FLEX's and UniFLEX's both
static QStringList viewMenu(QWidget *viewer) {
    QStringList l;
    if (QComboBox *c = viewer ? viewer->findChild<QComboBox *>() : nullptr) for (int i = 0; i < c->count(); ++i) l << c->itemText(i);
    return l;
}

static QAction *menuAction(MainWindow *w, const QString &menuTitle, const QString &text) {
    QMenu *m = menu(w, menuTitle);
    for (QAction *a : m ? m->actions() : QList<QAction *>()) if (a->text() == text) return a;
    return nullptr;
}

static QTreeWidgetItem *rowNamed(QTreeWidget *t, const QString &name) {
    QTreeWidgetItem *root = t->topLevelItem(0);
    for (int i = 0; root && i < root->childCount(); ++i) if (root->child(i)->text(0) == name) return root->child(i);
    return nullptr;
}

// Answers the next folder question with dir.
static void chooseFolder(const QString &dir) {
    QTimer::singleShot(50, qApp, [dir] {
        auto *f = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
        if (!f) return;
        f->findChild<QLineEdit *>("fileNameEdit")->setText(dir);
        QMetaObject::invokeMethod(f, "accept");
    });
}

// Answers what Extract and New disc image ask: the file dialog with path, the program's own dialog with its OK, a
// question with the button given, its text kept.
class Answers : public QObject {
public:
    QString path, asked;
    QMessageBox::StandardButton button = QMessageBox::No;
    Answers() {
        connect(&m_tick, &QTimer::timeout, this, [this] {
            auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!d) return;
            if (d->property("answered").toBool()) {          // back at it: it asked, and was told No
                if (qobject_cast<QFileDialog *>(d)) d->reject();
                return;
            }
            d->setProperty("answered", true);
            if (auto *f = qobject_cast<QFileDialog *>(d)) {
                f->findChild<QLineEdit *>("fileNameEdit")->setText(path);
                QMetaObject::invokeMethod(f, "accept", Qt::QueuedConnection);     // it may ask: not in the timer's slot
            } else if (auto *b = qobject_cast<QMessageBox *>(d)) {
                asked += b->text();
                if (QAbstractButton *x = b->button(button)) x->click(); else b->reject();
            } else {
                d->accept();
            }
        });
        m_tick.start(30);
    }
private:
    QTimer m_tick;
};

static QByteArray slurp(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>");
}

static bool spit(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

// Extract never overwrites a file without asking (deliberate change 26): No and Yes for a row, where the folder
// holds a file of the name there.
static void extractAsks(MainWindow *w, const QString &pane, const QString &row, const QString &there) {
    QTreeWidget *t = w->pane(pane);
    Answers a;
    QTemporaryDir td;
    const auto extract = [&](QMessageBox::StandardButton answer) {
        a.button = answer;
        a.asked.clear();
        w->action(Act::Extract)->trigger();
        QApplication::processEvents();
        return a.asked;
    };
    t->clearSelection();
    QTreeWidgetItem *it = rowNamed(t, row);
    CHECK(it, row + " is listed");
    if (!it) return;
    it->setSelected(true);
    w->updateUi();
    a.path = td.path() + "/empty";
    QDir().mkpath(a.path);
    QString asked = extract(QMessageBox::No);
    const QByteArray bytes = slurp(a.path + "/" + there);
    CHECK(asked.isEmpty() && bytes != "<missing>", "nothing there: " + there + " written, not asked: " + asked);
    a.path = td.path() + "/used";
    CHECK(spit(a.path + "/" + there, "mine"), "a file of that name there");
    asked = extract(QMessageBox::No);
    CHECK(asked == there + " already exists in that folder. Overwrite it?", "asked: " + asked);
    CHECK(slurp(a.path + "/" + there) == "mine" && QDir(a.path).entryList(QDir::Files).size() == 1,
          "No: it is as it was, and nothing else written");
    CHECK(!extract(QMessageBox::Yes).isEmpty() && slurp(a.path + "/" + there) == bytes, "Yes: overwritten");
}

// New disc image, a name typed without its extension: added, and a file of that name asked about (deliberate change
// 26).
static void newImageAsks(MainWindow *w) {
    Answers a;
    QTemporaryDir td;
    a.path = td.path() + "/untitled";
    const QString file = a.path + ".dsk";
    CHECK(spit(file, "mine"), "a file called untitled.dsk");
    QMetaObject::invokeMethod(w, "newImageDialog", Qt::DirectConnection);
    CHECK(a.asked == "untitled.dsk already exists in that folder. Overwrite it?", "asked: " + a.asked);
    CHECK(slurp(file) == "mine" && !QFileInfo::exists(a.path), "No: it is as it was, and nothing made");
    a.button = QMessageBox::Yes;
    QMetaObject::invokeMethod(w, "newImageDialog", Qt::DirectConnection);
    CHECK(QFileInfo(file).size() > 1000 && !QFileInfo::exists(a.path), "Yes: the new image");
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setApplicationVersion("test");
    if (argc < 2) { fprintf(stderr, "usage: guitest <dir made by flex_check.py make>\n"); return 2; }
    const QString dir = QString::fromLocal8Bit(argv[1]);
    dw::ui::DiscWindow::autoAnswer = true;

    printf("an empty window\n");
    auto *w = new MainWindow;
    w->show();
    CHECK(w->windowTitle().contains("FLEX Disk Wrangler"), "title: " + w->windowTitle());
    CHECK(w->statusBar()->currentMessage().startsWith("Open a FLEX or UniFLEX disc image"), "status: " + w->statusBar()->currentMessage());
    CHECK(!w->action(Act::View)->isEnabled() && !w->action(Act::Extract)->isEnabled() && w->action(Act::Open)->isEnabled(), "nothing to view or extract");

    printf("the menus, in the family's order\n");
    const QStringList file = menuTexts(menu(w, "&File")), edit = menuTexts(menu(w, "&Edit")), tools = menuTexts(menu(w, "&Tools"));
    QStringList wantFile = {"New &window", "&New disc image...", "&Open...", "|", "&Save", "Save &as...", "&Revert", "|"};
    if (AppSettings::offered()) wantFile << "Create &local config file..." << "|";      // only where portable settings exist
    wantFile << "&Close" << "&Quit";
    CHECK(file == wantFile, "File: " + file.join(", "));
    CHECK(edit == QStringList({"&View (text / hex)", "E&xtract to folder...", "|", "&Add files...", "New &directory...", "|", "&Copy", "&Paste", "|",
                               "Re&name...", "P&roperties...", "&Delete", "&Undelete...", "|", "Volume &name..."}), "Edit: " + edit.join(", "));
    CHECK(menuTexts(menu(w, "&View")) == QStringList({"Show &deleted files"}), "View: Show deleted files (core v1.8.0)");
    {
        QStringList bar;
        for (QAction *a : w->menuBar()->actions()) if (a->menu()) bar << a->text();
        CHECK(bar == QStringList({"&File", "&Edit", "&View", "&Tools", "&Help"}), "the menu bar: " + bar.join(", "));
    }
    CHECK(tools == QStringList({"&Check disc", "Disc &map...", "Clear &unused space...", "Disc &information", "|", "Copy &boot loader from...", "&Link boot loader to file", "|",
                                "Keep a .bak copy when saving"}), "Tools: " + tools.join(", "));

    printf("basic.dsk\n");
    CHECK(w->openFile(dir + "/basic.dsk"), "opened");
    CHECK(w->hasDisc() && w->document()->disk()->files().size() == 5, "five files");
    CHECK(w->windowTitle().startsWith("basic.dsk"), "title: " + w->windowTitle());
    const QString st = w->statusBar()->currentMessage();
    CHECK(st.startsWith("FLEX, 40 tracks of 10 sectors - 5 files") && !st.contains("read-only"), "status: " + st);
    QTreeWidget *t = w->pane();
    QTreeWidgetItem *readme = rowNamed(t, "README.TXT"), *prog = rowNamed(t, "PROG.CMD"), *ran = rowNamed(t, "DATA.RAN");
    CHECK(t->topLevelItem(0) && t->topLevelItem(0)->childCount() == 5 && readme && prog && ran, "a root row with the five files");
    CHECK(t->topLevelItem(0)->text(0).contains("basic.dsk") && t->topLevelItem(0)->text(0).contains("BASIC"), "root: " + t->topLevelItem(0)->text(0));
    if (!readme || !prog || !ran) { printf("%d FAILED\n", fails + 1); return 1; }
    CHECK(prog->text(1) == "WD" && prog->text(3).trimmed() == "12" && prog->text(5) == "1999-12-31", "PROG.CMD: WD, 12 sectors, 1999-12-31");
    CHECK(ran->text(4) == "Random" && ran->text(3).trimmed() == "13", "DATA.RAN: random, 13 sectors");
    CHECK(w->action(Act::AddFiles)->isEnabled() && w->action(Act::Paste)->isEnabled() && w->action(Act::NewImage)->isEnabled(),
          "Add files, Paste and New disc image");

    t->clearSelection();
    readme->setSelected(true);
    t->setCurrentItem(readme);
    w->updateUi();
    CHECK(w->action(Act::View)->isEnabled() && w->action(Act::Extract)->isEnabled() && w->action(Act::Copy)->isEnabled() &&
          w->action(Act::Properties)->isEnabled(), "a file selected: View, Extract, Copy, Properties");
    CHECK(w->action(Act::Rename)->isEnabled() && w->action(Act::Delete)->isEnabled(), "Rename and Delete");

    printf("View\n");
    w->viewSelected();
    ViewerDialog *v = w->findChild<ViewerDialog *>();
    CHECK(v && v->viewId() == "flextext" && v->shownText().startsWith("* A FLEX text file\n        LDA     #$41"), "FLEX text, spaces expanded: " + (v ? v->viewId() : QString("no dialog")));
    CHECK(viewMenu(v).count("Text") == 1, "one Text in the view menu: " + viewMenu(v).join(", "));
    if (v) v->close();

    printf("Extract\n");
    QTemporaryDir out;
    int files = 0;
    QStringList errors;
    QJsonArray json;
    QString err;
    QVector<dw::ui::DiscWindow::Item> all;
    for (const Flex::File &f : w->document()->disk()->files()) all << dw::ui::DiscWindow::Item(0, dw::fs::Path({f.name}));
    CHECK(w->extractTo(all, out.path(), &files, &errors, &json, &err) && files == 5 && errors.isEmpty(), "five files extracted: " + err + errors.join("; "));
    const QStringList got = QDir(out.path()).entryList(QDir::Files, QDir::Name);
    CHECK(got == QStringList({"data.ran", "empty", "hidden.sys", "prog.cmd", "readme.txt"}), "names in lower case: " + got.join(" "));
    QByteArray disc;
    w->document()->disc().volume(0)->read(dw::fs::Path({"README.TXT"}), &disc, &err);
    QFile f(out.path() + "/readme.txt");
    CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == disc, "README.TXT exactly as stored");
    CHECK(QFileInfo(out.path() + "/prog.cmd").lastModified().date() == QDate(1999, 12, 31), "dated as on the disc");

    printf("Extract where files are already\n");
    dw::ui::DiscWindow::autoAnswer = false;
    extractAsks(w, "flex", "README.TXT", "readme.txt");
    dw::ui::DiscWindow::autoAnswer = true;

    printf("Copy, Properties, Disc information, Check\n");
    w->copySelected();
    const QMimeData *m = QApplication::clipboard()->mimeData();
    CHECK(m && m->hasFormat(DW_MIME_CLIP), "the clipboard holds the copy");
    w->editProperties();
    CHECK(w->statusBar()->currentMessage() == "properties shown", "Properties shown, nothing changed");
    QMetaObject::invokeMethod(w, "discInfo");
    CHECK(w->statusBar()->currentMessage() == "info shown", "Disc information shown");
    w->checkDisc();
    CHECK(w->statusBar()->currentMessage().contains("No problems found"), "Check: " + w->statusBar()->currentMessage());
    CHECK(!w->document()->dirty(), "nothing changed");

    printf("changing a disc (a copy of basic.dsk)\n");
    QTemporaryDir work;
    const QString img = work.path() + "/basic.dsk";
    QFile::copy(dir + "/basic.dsk", img);
    QFile(img).setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    auto *w3 = new MainWindow;
    CHECK(w3->openFile(img) && w3->writable(0), "opened, writable");
    QDir().mkpath(work.path() + "/host");
    QFile h1(work.path() + "/host/notes.txt"), h2(work.path() + "/host/empty.txt");
    if (h1.open(QIODevice::WriteOnly)) { h1.write("notes\r"); h1.close(); }
    if (h2.open(QIODevice::WriteOnly)) h2.close();
    w3->importPaths({work.path() + "/host/notes.txt", work.path() + "/host/empty.txt"});
    const Flex::Disk *d3 = w3->document()->disk();
    CHECK(d3->indexOf("NOTES.TXT") >= 0 && d3->indexOf("EMPTY.TXT") < 0 && w3->document()->dirty(), "Add files: NOTES.TXT added, the empty file not");
    CHECK(w3->statusBar()->currentMessage().startsWith("Add files:") || w3->statusBar()->currentMessage().contains("Added 1 file"),
          "the summary: " + w3->statusBar()->currentMessage());
    CHECK(rowNamed(w3->pane(), "NOTES.TXT"), "its row");
    CHECK(w3->renameFile(dw::ui::DiscWindow::Item(0, dw::fs::Path({"NOTES.TXT"})), "memo.txt", &err) && d3->indexOf("MEMO.TXT") >= 0,
          "Rename: NOTES.TXT is MEMO.TXT: " + err);
    CHECK(!w3->renameFile(dw::ui::DiscWindow::Item(0, dw::fs::Path({"PROG.CMD"})), "X.CMD", &err) && err.contains("write-protected"),
          "a protected file isn't renamed: " + err);
    dw::ui::DiscWindow::PropertyChange pc;
    pc.item = dw::ui::DiscWindow::Item(0, dw::fs::Path({"MEMO.TXT"}));
    pc.attrs = {{"write", true}, {"catalog", true}};
    CHECK(w3->applyProperties({pc}, &err) && (d3->files()[d3->indexOf("MEMO.TXT")].attr & 0xF0) == 0x90, "Properties: MEMO.TXT W and C: " + err);
    w3->refresh();                      // what editProperties does after applying its dialog's changes
    CHECK(rowNamed(w3->pane(), "MEMO.TXT") && rowNamed(w3->pane(), "MEMO.TXT")->text(1) == "WC", "the Attr column says WC");
    CHECK(w3->applyVolumeAttrs(0, {{"label", "CHANGED"}, {"number", 12}}, &err) && d3->sir().labelText() == "CHANGED" && d3->sir().volumeNumber == 12,
          "Volume name: CHANGED, 12: " + err);
    CHECK(!w3->deleteFiles({dw::ui::DiscWindow::Item(0, dw::fs::Path({"MEMO.TXT"}))}, &err) && err.contains("write-protected"),
          "a write-protected file isn't deleted: " + err);
    CHECK(w3->deleteFiles({dw::ui::DiscWindow::Item(0, dw::fs::Path({"README.TXT"}))}, &err) && d3->indexOf("README.TXT") < 0, "README.TXT deleted: " + err);
    CHECK(w3->windowTitle().contains("*"), "the title shows the change: " + w3->windowTitle());
    CHECK(w3->save() && !w3->document()->dirty() && !w3->windowTitle().contains("*"), "saved");
    auto *w4 = new MainWindow;
    CHECK(w4->openFile(img) && w4->document()->disk()->indexOf("MEMO.TXT") >= 0 && w4->document()->disk()->sir().labelText() == "CHANGED" &&
          w4->document()->disc().volume(0)->check().ok(), "opened again: the changes, no errors");
    delete w4;

    printf("a new disc, and a boot loader\n");
    // a disc to copy a loader from: one made here, with bytes put in sectors 1 and 2
    const QString src = work.path() + "/system.dsk";
    const dw::fs::Preset *pr = Flex::findPreset("flex-40x10");
    QByteArray loader;
    for (int i = 0; i < 512; ++i) loader.append(char(i * 3 + 1));
    Flex::OpenedDisc sd;
    CHECK(pr && Flex::createBlank(src, *pr, "SYSTEM", 1, QDate(), QByteArray(), &err), "system.dsk made: " + err);
    {
        dw::device::Container c;
        c.open(src, &err);
        const dw::fs::Verdict v0 = Flex::verdict(c, src);
        if (v0.bestCandidate() && sd.open(src, std::any_cast<Flex::ProbeResult>(v0.bestCandidate()->data), &err))
            sd.disc().transact([&](QString *e) { return sd.disk()->setBootSectors(loader, Flex::TS(), e); }, &err) && sd.save(false, &err);
    }
    auto *w5 = new MainWindow;
    const QString made = work.path() + "/new.dsk";
    CHECK(w5->newImage(made, "flex-35x10", "BLANK", 3, src, &err) && w5->hasDisc(), "New disc image: 35 x 10, with system.dsk's loader: " + err);
    if (w5->hasDisc()) {
        const Flex::Disk *nd = w5->document()->disk();
        CHECK(nd->sir().labelText() == "BLANK" && nd->sir().volumeNumber == 3 && nd->files().isEmpty() && nd->hasLoader() && nd->bootLink().isNull() &&
              !w5->document()->dirty(), "opened: BLANK, 3, empty, the loader copied, not linked");
        CHECK(w5->statusBar()->currentMessage().contains("with the boot loader of system.dsk"), "status: " + w5->statusBar()->currentMessage());
        QFile sys(work.path() + "/host/flex.sys");
        if (sys.open(QIODevice::WriteOnly)) { sys.write(QByteArray(2000, 's')); sys.close(); }
        w5->importPaths({sys.fileName()});
        CHECK(w5->linkBootLoader(dw::ui::DiscWindow::Item(0, dw::fs::Path({"FLEX.SYS"})), &err) && nd->bootLink() == Flex::TS(1, 1),
              "Link boot loader to FLEX.SYS: 1/1: " + err);
        QString done;
        CHECK(w5->copyBootLoader(src, &done, &err) && done.contains("linked to FLEX.SYS (1/1)") && nd->bootLink() == Flex::TS(1, 1),
              "Copy boot loader again: linked to FLEX.SYS at once: " + done + err);
    }
    QString e5;
    CHECK(!w5->newImage(work.path() + "/x.dsk", "flex-40x10", "X", 0, dir + "/basic.dsk", &e5) && e5.contains("no boot loader"),
          "a loader from a disc that has none: refused: " + e5);
    delete w5;
    delete w3;

    printf("a UniFLEX disc (uf-basic.dsk): a tree, changed as UniFLEX changes it\n");
    auto *w6 = new MainWindow;
    w6->show();
    QFile::copy(dir + "/uf-basic.dsk", work.path() + "/uf-basic.dsk");
    CHECK(w6->openFile(work.path() + "/uf-basic.dsk") && w6->hasUniflex() && !w6->hasFlex(), "opened as UniFLEX (a copy)");
    dw::ui::VolumePane *up = w6->pane("uniflex");
    CHECK(up && w6->tabWidget()->currentWidget() == up && w6->tabWidget()->count() == 1 && !w6->tabWidget()->tabBar()->isVisible(),
          "the UniFLEX pane, alone, no tabs");
    const QString ust = w6->statusBar()->currentMessage();
    CHECK(ust.startsWith("UniFLEX, 600 blocks - 12 files in 5 directories") && !ust.contains("read-only"), "status: " + ust);
    QTreeWidgetItem *uroot = up ? up->topLevelItem(0) : nullptr;
    CHECK(uroot && uroot->text(0).contains("uf-basic.dsk") && uroot->text(0).contains("basic"), "root: " + (uroot ? uroot->text(0) : QString()));
    QTreeWidgetItem *usrc = childNamed(uroot, "src"), *ureadme = childNamed(uroot, "readme"), *uprog = childNamed(uroot, "Prog");
    QTreeWidgetItem *sub = childNamed(usrc, "sub"), *tty = childNamed(childNamed(uroot, "dev"), "tty0");
    CHECK(usrc && ureadme && uprog && sub && childNamed(sub, "deep.c") && tty, "rows for the tree: src/sub/deep.c, dev/tty0, readme, Prog");
    if (ureadme && uprog && tty) {
        CHECK(ureadme->text(1) == "rw-rw-" && ureadme->text(4).trimmed() == "49" && !ureadme->text(5).isEmpty(), "readme: rw-rw-, 49 bytes, a time");
        CHECK(uprog->text(1) == "rwxr-x" && uprog->text(2).trimmed() == "3", "Prog: rwxr-x, owner 3");
        CHECK(tty->text(4) == "character device 3, 1", "dev/tty0: " + tty->text(4));
    }
    CHECK(w6->action(Act::AddFiles)->isEnabled() && w6->action(Act::Paste)->isEnabled() && w6->action(Act::NewDirectory)->isEnabled() &&
          w6->action(Act::NewImage)->isEnabled(), "Add files, Paste and New directory there; New disc image (FLEX) too");
    QAction *volName = menuAction(w6, "&Edit", "Volume &name..."), *bootFrom = menuAction(w6, "&Tools", "Copy &boot loader from...");
    CHECK(volName && volName->isEnabled() && bootFrom && !bootFrom->isEnabled(), "Volume name there (the SIR's names); the boot loader greyed");
    if (ureadme) {
        up->clearSelection();
        ureadme->setSelected(true);
        up->setCurrentItem(ureadme);
        w6->updateUi();
        CHECK(w6->action(Act::View)->isEnabled() && w6->action(Act::Extract)->isEnabled() && w6->action(Act::Properties)->isEnabled() &&
              w6->action(Act::Rename)->isEnabled() && w6->action(Act::Delete)->isEnabled(), "a file selected: View, Extract, Properties, Rename, Delete");
        w6->viewSelected();
        ViewerDialog *uv = w6->findChild<ViewerDialog *>();
        CHECK(uv && uv->viewId() == "uniflextext" && uv->shownText() == "UniFLEX test disc\n\tindented with a TAB\nlast line\n",
              "UniFLEX text: CR lines, the TAB kept: " + (uv ? uv->viewId() + " " + uv->shownText().left(40) : QString("no dialog")));
        CHECK(viewMenu(uv).count("Text") == 1, "one Text in the view menu: " + viewMenu(uv).join(", "));
        if (uv) uv->close();
    }
    QTemporaryDir uout;
    int ufiles = 0;
    QStringList uerrors;
    QJsonArray ujson;
    CHECK(w6->extractTo({dw::ui::DiscWindow::Item(0, dw::fs::Path({"src"})), dw::ui::DiscWindow::Item(0, dw::fs::Path({"Prog"}))},
                        uout.path(), &ufiles, &uerrors, &ujson, &err) && uerrors.isEmpty(), "extract src/ and Prog: " + err + uerrors.join("; "));
    CHECK(QFileInfo(uout.path() + "/Prog").size() == 768 && QFileInfo(uout.path() + "/src/sub/deep.c").size() == 30 &&
          QFileInfo(uout.path() + "/src/big.dat").size() == 160 * 512 + 33, "the tree comes out, names as they are: Prog, src/sub/deep.c, src/big.dat");
    QFile ur(uout.path() + "/src/holey");
    CHECK(ur.open(QIODevice::ReadOnly) && ur.readAll() == QByteArray(512, 'A') + QByteArray(1024, '\0') + QByteArray(100, 'B'), "holey, its unwritten blocks as zeros");
    CHECK(QFileInfo(uout.path() + "/Prog").lastModified().toUTC() == QDateTime(QDate(1985, 4, 25), QTime(19, 24, 40), QTimeZone::utc()),
          "dated from its fdn: " + QFileInfo(uout.path() + "/Prog").lastModified().toUTC().toString(Qt::ISODate));
    QMetaObject::invokeMethod(w6, "discInfo");
    CHECK(w6->statusBar()->currentMessage() == "info shown", "Disc information");
    // changes: a directory made, files copied into it, a rename in place; then saved and read again
    CHECK(w6->makeDirectory(dw::fs::Path({"src"}), "made", &err) && w6->document()->uniflex()->find({"src", "made"}) >= 0,
          "New directory: src/made: " + err);
    QDir().mkpath(work.path() + "/uhost");
    QFile uh(work.path() + "/uhost/Notes.Txt");
    if (uh.open(QIODevice::WriteOnly)) { uh.write("notes\r"); uh.close(); }
    w6->importPaths({uh.fileName()}, dw::fs::Path({"src", "made"}));
    const int un = w6->document()->uniflex()->find({"src", "made", "Notes.Txt"});
    CHECK(un >= 0, "Add files into src/made: Notes.Txt, its case kept");
    CHECK(w6->renameFile(dw::ui::DiscWindow::Item(0, dw::fs::Path({"src", "made", "Notes.Txt"})), "notes", &err) &&
          w6->document()->uniflex()->find({"src", "made", "notes"}) >= 0, "renamed in its own directory: " + err);
    // dragging within the tree moves: a top-level directory dropped on another goes into it, once, not copied into itself
    {
        auto *fp = qobject_cast<FlexPane *>(up);
        QTreeWidgetItem *root = up->topLevelItem(0);
        QTreeWidgetItem *binRow = childNamed(root, "bin"), *srcRow = childNamed(root, "src");
        CHECK(fp && binRow && srcRow, "rows for bin and src");
        if (fp && binRow && srcRow) {
            up->clearSelection();
            binRow->setSelected(true);
            up->setCurrentItem(binRow);                  // the row dragged is the current one, as in a real drag
            QMimeData *md = fp->makeMime({binRow});
            CHECK(md && md->hasFormat(DW_MIME_ITEMS) && dw::ui::VolumePane::fromThisProcess(md), "the drag names its items and this window");
            if (md) emit up->internalDrop(md->data(DW_MIME_ITEMS), srcRow);
            delete md;
            QApplication::processEvents();
            const UniFlex::Fs *ufs = w6->document()->uniflex();
            CHECK(ufs->find({"src", "bin", "hello"}) >= 0 && ufs->find({"bin"}) < 0 && ufs->find({"bin", "bin"}) < 0 &&
                  ufs->find({"src", "bin", "bin"}) < 0 && ufs->check().ok(),
                  "/bin dropped on /src: moved to /src/bin, nothing copied, the disc clean: " + w6->statusBar()->currentMessage());
        }
        int moved = 0;
        CHECK(!w6->moveItems({dw::ui::DiscWindow::Item(0, dw::fs::Path({"src"}))}, dw::fs::Path({"src", "bin"}), &moved, &err) &&
              err.contains("into itself") && w6->document()->uniflex()->find({"src", "bin"}) >= 0, "a directory into one inside it: refused: " + err);
        err.clear();
        CHECK(w6->moveItems({dw::ui::DiscWindow::Item(0, dw::fs::Path({"src", "bin", "hello"}))}, dw::fs::Path(), &moved, &err) && moved == 1 &&
              w6->document()->uniflex()->find({"hello"}) >= 0, "a file to the root: " + err);
        CHECK(w6->moveItems({dw::ui::DiscWindow::Item(0, dw::fs::Path({"readme"}))}, dw::fs::Path(), &moved, &err) && moved == 0,
              "already there: nothing moved: " + err);
        QFile clash(work.path() + "/uhost/readme");
        if (clash.open(QIODevice::WriteOnly)) { clash.write("other\r"); clash.close(); }
        w6->importPaths({clash.fileName()}, dw::fs::Path({"src"}));
        err.clear();
        CHECK(!w6->moveItems({dw::ui::DiscWindow::Item(0, dw::fs::Path({"src", "readme"}))}, dw::fs::Path(), &moved, &err) &&
              err.contains("already has") && w6->document()->uniflex()->find({"src", "readme"}) >= 0, "a name the directory has: refused, never replaced: " + err);
        err.clear();
        // a drop below the rows goes to the root, not to the selected row (the one being dragged)
        QTreeWidgetItem *sub = childNamed(childNamed(up->topLevelItem(0), "src"), "sub");
        if (sub) {
            up->setCurrentItem(sub);
            QMimeData *md = fp->makeMime({sub});
            if (md) emit up->internalDrop(md->data(DW_MIME_ITEMS), nullptr);
            delete md;
            QApplication::processEvents();
        }
        CHECK(w6->document()->uniflex()->find({"sub", "deep.c"}) >= 0 && w6->document()->uniflex()->find({"src", "sub"}) < 0 &&
              w6->document()->uniflex()->check().ok(), "src/sub dropped below the rows: moved to the root");
        // hovering during a drag makes the folder the drop will land in current: a folder, a file's folder, the root below
        QTreeWidgetItem *hroot = up->topLevelItem(0);
        QTreeWidgetItem *hsrc = childNamed(hroot, "src"), *hdev = childNamed(hroot, "dev");
        QTreeWidgetItem *hholey = childNamed(hsrc, "holey"), *hread = childNamed(hroot, "readme");
        QMimeData *hm = (fp && hread) ? fp->makeMime({hread}) : nullptr;
        auto hover = [&](const QPoint &at) {             // Qt sends a drag move only where a drag enter was taken
            QDragEnterEvent enter(at, Qt::CopyAction, hm, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(up->viewport(), &enter);
            QDragMoveEvent ev(at, Qt::CopyAction, hm, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(up->viewport(), &ev);
            return ev.isAccepted();
        };
        CHECK(hm && hholey && hdev, "rows for hovering");
        if (hm && hholey && hdev) {
            up->expandAll();
            CHECK(hover(up->visualItemRect(hdev).center()) && up->currentItem() == hdev, "over dev: dev highlighted");
            CHECK(hover(up->visualItemRect(hholey).center()) && up->currentItem() == hsrc, "over src/holey: its folder src highlighted");
            CHECK(hover(QPoint(5, up->viewport()->height() - 2)) && up->currentItem() == hroot, "below the rows: the root highlighted");
        }
        delete hm;
        if (QTreeWidgetItem *rd = childNamed(up->topLevelItem(0), "readme")) {   // readme selected again, as before the drags
            up->clearSelection();
            rd->setSelected(true);
            up->setCurrentItem(rd);
        }
    }
    CHECK(w6->windowTitle().contains("*"), "the title marks the change: " + w6->windowTitle());
    CHECK(w6->save() && !w6->windowTitle().contains("*"), "saved");
    err.clear();
    auto *fresh = new MainWindow;
    CHECK(fresh->newImage(work.path() + "/uf-new.dsk", "uniflex-ds-dd", "fresh pack", 3, QString(), &err) && fresh->hasUniflex() &&
          fresh->document()->uniflex()->sir().packNameText() == "fresh pack" && fresh->document()->uniflex()->sir().number == 3 &&
          fresh->document()->uniflex()->check().ok() && fresh->writable(0) && QFileInfo(work.path() + "/uf-new.dsk").size() == 2464 * 512,
          "New disc image, UniFLEX double-sided double density: 2464 blocks, the pack name and number, clean, writable: " + err);
    delete fresh;
    auto *again = new MainWindow;
    CHECK(again->openFile(work.path() + "/uf-basic.dsk") && again->document()->uniflex()->find({"src", "made", "notes"}) >= 0 &&
          again->document()->uniflex()->check().ok(), "read again: the change is there, the disc checks clean");
    delete again;
    w6->checkDisc();
    CHECK(w6->document()->disc().validateAll().ok(), "Check disc: clean");
    w6->editProperties();
    CHECK(w6->statusBar()->currentMessage() == "properties shown", "Properties");
    dw::ui::DiscWindow::autoAnswer = false;
    extractAsks(w6, "uniflex", "src", "notes");          // a folder's files: flat
    dw::ui::DiscWindow::autoAnswer = true;
    delete w6;

    auto *w7 = new MainWindow;
    CHECK(w7->openFile(dir + "/uf-bad-map.dsk") && w7->hasUniflex() && w7->statusBar()->currentMessage().contains("the disc has errors"),
          "a damaged UniFLEX disc opens, its errors in the status line: " + w7->statusBar()->currentMessage());
    QTreeWidgetItem *bigRow = childNamed(childNamed(w7->pane("uniflex")->topLevelItem(0), "src"), "big.dat");
    CHECK(bigRow && bigRow->toolTip(0).contains("outside the volume"), "the broken file says why: " + (bigRow ? bigRow->toolTip(0) : QString()));
    delete w7;

    printf("the disc map and Clear unused space (series map-flex)\n");
    {
        using dw::fs::Use;
        auto count = [](const dw::fs::UsageMap &m, Use u) { int n = 0; for (const dw::fs::UsageCell &c : m.cells) n += c.use == u && !c.bad; return n; };
        auto ownerOf = [](const dw::fs::UsageMap &m, const dw::fs::Path &p) { for (int i = 0; i < m.owners.size(); ++i) if (m.owners[i].path == p) return i; return -1; };
        auto mapOf = [](MainWindow *x) { x->action(Act::DiscMap)->trigger(); QApplication::processEvents(); return x->discMapWindow(); };
        auto clearFromMap = [](dw::ui::DiscMapWindow *m) {
            QPushButton *clear = nullptr;
            for (QPushButton *b : m->findChildren<QPushButton *>()) if (b->text().startsWith("Clear unused")) clear = b;
            if (clear && clear->isEnabled()) clear->click();
            QApplication::processEvents();
            return clear != nullptr;
        };
        // free cells whose bytes (after the ones the filesystem keeps there) aren't all E5
        auto notFill = [](MainWindow *x, const dw::fs::UsageMap &m) {
            int n = 0;
            for (int i = 0; i < m.cells.size(); ++i) {
                if (!dw::fs::useIsFree(m.cells[i].use)) continue;
                QByteArray b;
                x->document()->disc().sectorBytes(m, i, &b);
                const int from = m.cells[i].keep >= 0 ? m.keeps[m.cells[i].keep].last().second : 0;
                if (b.mid(from).count(char(0xE5)) != b.size() - from) ++n;
            }
            return n;
        };
        QTemporaryDir mw;
        QFile::copy(dir + "/basic.dsk", mw.path() + "/map.dsk");
        auto *fm = new MainWindow;
        fm->show();
        QString err;
        CHECK(fm->openFile(mw.path() + "/map.dsk") && fm->writable(0) && fm->action(Act::DiscMap)->isEnabled() && fm->action(Act::ClearUnused)->isEnabled(),
              "basic.dsk: Disc map and Clear unused space enabled");
        QByteArray progData;
        fm->document()->disc().volume(0)->read(dw::fs::Path({"PROG.CMD"}), &progData, &err);
        CHECK(fm->deleteFiles({dw::ui::DiscWindow::Item(0, dw::fs::Path({"README.TXT"}))}, &err), "README.TXT deleted (its chain to the end of the free chain): " + err);
        dw::ui::DiscMapWindow *m = mapOf(fm);
        CHECK(m && m->isVisible(), "the map opens beside the window");
        if (m) {
            const dw::fs::UsageMap &mp = m->map();
            printf("  %d cells, %d tracks; system %d, directory %d, file %d, deleted %d, free %d\n", int(mp.cells.size()), int(mp.tracks.size()),
                   count(mp, Use::System), count(mp, Use::Directory), count(mp, Use::File), count(mp, Use::Deleted), count(mp, Use::FreeBlank));
            CHECK(mp.tracks.size() == 40 && mp.cells.size() == 400 && mp.tracks[0].ids.value(0) == 1 && mp.notes.isEmpty() && mp.conflicts == 0,
                  "40 tracks of 10 sectors, IDs from 1, nothing left unsaid");
            CHECK(count(mp, Use::System) == 3 && mp.units.value(0) == "sector", "track 0's sectors 1, 2 and 4 system; the unit is the logical sector");
            const int del = ownerOf(mp, dw::fs::Path({"?EADME.TXT"})), prog = ownerOf(mp, dw::fs::Path({"PROG.CMD"}));
            CHECK(del >= 0 && mp.owners[del].deleted && count(mp, Use::Deleted) > 0, "the deleted README.TXT shown as ?EADME.TXT, a deleted file");
            QTreeWidgetItem *row = rowNamed(fm->pane(), "PROG.CMD");
            fm->pane()->clearSelection();
            if (row) row->setSelected(true);
            QApplication::processEvents();
            CHECK(prog >= 0 && m->grid()->highlight().size() == 1 && m->grid()->highlight().contains(prog), "PROG.CMD selected: its cells picked out");
            int cell = -1;
            for (int i = 0; i < mp.cells.size() && cell < 0; ++i) if (mp.cells[i].owner == prog) cell = i;
            fm->pane()->clearSelection();
            QApplication::processEvents();
            m->showCell(cell);
            emit m->grid()->ownerClicked(prog);
            QApplication::processEvents();
            CHECK(fm->selectedFiles().size() == 1 && fm->selectedFiles()[0].path == dw::fs::Path({"PROG.CMD"}), "a click on its cell selects PROG.CMD");
            CHECK(m->detailText().contains("PROG.CMD"), "the sector's details name the file");
            CHECK(clearFromMap(m), "Clear unused space from the map's button");
            const dw::fs::UsageMap &after = m->map();
            QByteArray back;
            fm->document()->disc().volume(0)->read(dw::fs::Path({"PROG.CMD"}), &back, &err);
            CHECK(fm->document()->dirty() && count(after, Use::Deleted) == 0 && count(after, Use::FreeData) == 0 && notFill(fm, after) == 0,
                  "cleared: no deleted file left, every free sector E5 after its link and record number");
            // a deleted entry keeps only its $FF (a live entry follows it) or is all zero
            int left = 0;
            const Flex::Disk *dk = fm->document()->disk();
            for (const Flex::TS &ts : dk->dirSectors()) {
                QByteArray b;
                dk->readSector(ts, &b, &err);
                for (int i = 0; i < Flex::EntriesPerDirSector; ++i) {
                    const QByteArray e = b.mid(16 + i * Flex::EntrySize, Flex::EntrySize);
                    if ((quint8(e[0]) == 0 || quint8(e[0]) & 0x80) && e.mid(1).count('\0') != e.size() - 1) ++left;
                }
            }
            CHECK(back == progData && left == 0 && fm->document()->disc().validateAll().ok(),
                  "PROG.CMD the same, nothing left of a deleted entry but its mark, the disc checks clean");
            fm->revert();
            QApplication::processEvents();
            CHECK(count(m->map(), Use::Deleted) == 0 && ownerOf(m->map(), dw::fs::Path({"README.TXT"})) >= 0 && count(m->map(), Use::FreeData) == 0,
                  "Revert (the deletion too): the map shows README.TXT again");
            m->close();
        }
        delete fm;

        // UniFLEX: a raw file drawn in its 8" tracks
        QFile::copy(dir + "/uf-basic.dsk", mw.path() + "/map-uf.dsk");
        auto *um = new MainWindow;
        um->show();
        CHECK(um->openFile(mw.path() + "/map-uf.dsk") && um->hasUniflex() && um->action(Act::DiscMap)->isEnabled(), "uf-basic.dsk: Disc map enabled");
        dw::ui::DiscMapWindow *m2 = mapOf(um);
        if (m2) {
            const dw::fs::UsageMap &mp = m2->map();
            // its SIR says double density, two sides, but its 616 blocks aren't whole cylinders of 32: rows of 28
            CHECK(mp.synthetic && mp.tracks.size() == 22 && mp.tracks[0].ids.size() == 28 && mp.units.value(0) == "block" && mp.conflicts == 0 &&
                  mp.totals()[int(Use::Unreadable)].sectors == 0,
                  QString("drawn as %1 rows of %2 blocks, none unreadable; the unit the block").arg(mp.tracks.size()).arg(mp.tracks.value(0).ids.size()));
            CHECK(mp.cells[0].use == Use::System && mp.cells[1].use == Use::Directory && ownerOf(mp, dw::fs::Path({"src"})) >= 0,
                  "the boot block, the SIR, the src directory's blocks");
            CHECK(clearFromMap(m2) && count(m2->map(), Use::FreeData) == 0 && notFill(um, m2->map()) == 0 && um->document()->disc().validateAll().ok(),
                  "cleared from the map: every free block E5 (a list block after its first 300 bytes); clean");
            m2->close();
        } else CHECK(false, "the UniFLEX map opens");
        delete um;

        // a UniFLEX Winchester (306 cylinders, 6 heads, 17 sectors: 31212 blocks): a strip, its runs listed
        {
            QFile f(mw.path() + "/wd.dsk");
            f.open(QIODevice::WriteOnly);
            f.write(UniFlex::formatDisc(306, 6, 17, 0xFF, 0x14, QByteArray(), "wd", 0, 0x20000000));
            f.close();
        }
        auto *hm = new MainWindow;
        hm->show();
        CHECK(hm->openFile(mw.path() + "/wd.dsk") && hm->hasUniflex(), "a 31212-block UniFLEX Winchester opens");
        dw::ui::DiscMapWindow *m3 = mapOf(hm);
        if (m3) {
            const dw::fs::UsageMap &mp = m3->map();
            printf("  %d cells, %d runs, %d strip rows, %d blocks a row as tracks\n", int(mp.cells.size()), int(m3->runs().size()), m3->grid()->rows(),
                   int(mp.tracks.value(0).ids.size()));
            CHECK(mp.cells.size() == 31212 && mp.tracks.value(0).ids.size() == 17 && m3->grid()->stripWidth() > 0 &&
                  m3->runsList()->topLevelItemCount() == m3->runs().size() && m3->runs().size() >= 3, "drawn as a strip of runs, listed under it");
            if (m3->runs().size() > 2) {
                m3->runsList()->setCurrentItem(m3->runsList()->topLevelItem(2));
                CHECK(m3->grid()->current() == m3->runs()[2].first, "a row of the runs list goes to its first block");
            }
            m3->close();
        } else CHECK(false, "the Winchester's map opens");
        delete hm;

        // a damaged disc: its map, and nothing to clear
        auto *bm = new MainWindow;
        CHECK(bm->openFile(dir + "/bad-chain.dsk") && bm->action(Act::DiscMap)->isEnabled() && !bm->action(Act::ClearUnused)->isEnabled(),
              "a damaged disc: Disc map, but no Clear unused space");
        delete bm;
    }

    printf("undelete (series undelete): View > Show deleted files, Edit > Undelete, the map's button\n");
    {
        auto deletedRows = [](MainWindow *x) {
            QVector<QTreeWidgetItem *> out;
            QList<QTreeWidgetItem *> q;
            dw::ui::VolumePane *p = x->hasUniflex() ? x->pane("uniflex") : x->pane();
            for (int i = 0; p && i < p->topLevelItemCount(); ++i) q << p->topLevelItem(i);
            while (!q.isEmpty()) {
                QTreeWidgetItem *it = q.takeFirst();
                if (dw::ui::VolumePane::rowOf(it).isDeleted()) out << it;
                for (int i = 0; i < it->childCount(); ++i) q << it->child(i);
            }
            return out;
        };
        auto choose = [](MainWindow *x, QTreeWidgetItem *it) {
            QTreeWidget *p = it->treeWidget();
            p->clearSelection();
            it->setSelected(true);
            p->setCurrentItem(it);
            QApplication::processEvents();
        };
        QTemporaryDir ud;
        QFile::copy(dir + "/basic.dsk", ud.path() + "/u.dsk");
        auto *uw = new MainWindow;
        uw->show();
        QString err;
        CHECK(uw->openFile(ud.path() + "/u.dsk") && uw->writable(0), "a copy of basic.dsk");
        dw::fs::Volume *v = uw->document()->disc().volume(0);
        QByteArray readme, ran, got;
        v->read(dw::fs::Path({"README.TXT"}), &readme, &err);
        v->read(dw::fs::Path({"DATA.RAN"}), &ran, &err);
        QAction *show = uw->action(Act::ShowDeleted), *und = uw->action(Act::Undelete);
        CHECK(uw->deleteFiles({dw::ui::DiscWindow::Item(0, dw::fs::Path({"README.TXT"})), dw::ui::DiscWindow::Item(0, dw::fs::Path({"DATA.RAN"}))}, &err) &&
                  uw->save(), "README.TXT and DATA.RAN (random) deleted, saved: " + err);
        CHECK(show && und && show->isEnabled() && !show->isChecked() && !und->isEnabled() && deletedRows(uw).isEmpty(), "Show deleted files off; Undelete greyed");
        show->trigger();
        QApplication::processEvents();
        QVector<QTreeWidgetItem *> rows = deletedRows(uw);
        auto rowOf = [&](const QString &text) -> QTreeWidgetItem * { for (QTreeWidgetItem *r : rows) if (r->text(0) == text) return r; return nullptr; };
        QTreeWidgetItem *rd = rowOf("?EADME.TXT  (deleted)"), *rr = rowOf("?ATA.RAN  (deleted)"), *old = rowOf("?LDFILE.BAK  (deleted)");
        CHECK(rows.size() == 3 && rd && rr && old && rd->toolTip(0) == "Deleted: it can be undeleted" && rd->font(0).italic() &&
                  rr->toolTip(0) == "Deleted: it can be undeleted",
              QString("on: ?EADME.TXT and ?ATA.RAN greyed, can be undeleted (%1 rows)").arg(rows.size()));
        CHECK(old && old->toolTip(0) == "Deleted: it can't be undeleted: its entry names no sectors (FLEX marks a file deleted when nothing was written to it)",
              "basic.dsk's own ?LDFILE.BAK (no sectors): " + (old ? old->toolTip(0) : QString()));
        CHECK(uw->statusBar()->currentMessage() == "3 deleted files shown", "status: " + uw->statusBar()->currentMessage());
        if (rd) {
            choose(uw, rd);
            CHECK(und->isEnabled() && !uw->action(Act::Delete)->isEnabled(), "chosen: Undelete enabled, Delete not");
            QTemporaryDir td;              // Extract: that file alone, the disc unchanged (deliberate change 25)
            chooseFolder(td.path());
            CHECK(uw->action(Act::Extract)->isEnabled(), "Extract enabled");
            uw->action(Act::Extract)->trigger();
            QApplication::processEvents();
            const QStringList files = QDir(td.path()).entryList(QDir::Files);
            QFile f(td.path() + "/_eadme.txt");
            CHECK(files == QStringList("_eadme.txt") && f.open(QIODevice::ReadOnly) && f.readAll() == readme &&
                      !uw->document()->dirty() && deletedRows(uw).size() == 3,
                  "Extract: the deleted file and no other, its bytes: " + files.join(","));
            und->trigger();                // autoAnswer: the ? becomes X
            QApplication::processEvents();
            CHECK(v->read(dw::fs::Path({"XEADME.TXT"}), &got, &err) && got == readme && uw->document()->dirty() && v->check().ok(),
                  "restored as XEADME.TXT, the same bytes, staged, the disc checks: " + err);
            CHECK(uw->statusBar()->currentMessage() == "Undeleted ?EADME.TXT as /XEADME.TXT", "status: " + uw->statusBar()->currentMessage());
        }
        uw->action(Act::DiscMap)->trigger();
        QApplication::processEvents();
        dw::ui::DiscMapWindow *m = uw->discMapWindow();
        int cell = -1;
        if (m)
            for (int i = 0; i < m->map().cells.size() && cell < 0; ++i) {
                const int o = m->map().cells[i].owner;
                if (o >= 0 && m->map().owners[o].path == dw::fs::Path({"?ATA.RAN"})) cell = i;
            }
        CHECK(m && cell >= 0, "the map shows ?ATA.RAN");
        if (m && cell >= 0) {
            m->showCell(cell);
            CHECK(m->undeleteShown(), "its sector: an Undelete button");
            m->requestUndelete();
            QApplication::processEvents();
            CHECK(v->read(dw::fs::Path({"XATA.RAN"}), &got, &err) && got == ran && deletedRows(uw).size() == 1,
                  "undeleted from the map: XATA.RAN, its data the same (without its map sectors): " + err);
            m->close();
        }
        uw->action(Act::Revert)->trigger();
        QApplication::processEvents();
        v = uw->document()->disc().volume(0);
        CHECK(v && !uw->document()->dirty() && deletedRows(uw).size() == 3, "Revert: both deleted again");
        delete uw;

        // UniFLEX: the names unlink left, listed, none restorable
        QFile::copy(dir + "/uf-basic.dsk", ud.path() + "/uf.dsk");
        auto *fw = new MainWindow;
        fw->show();
        CHECK(fw->openFile(ud.path() + "/uf.dsk") && fw->hasUniflex() && fw->writable(0), "a copy of uf-basic.dsk");
        QVector<dw::fs::Entry> l;
        dw::fs::Volume *uv = fw->document()->disc().volume(0);
        QString first;
        if (uv && uv->list(dw::fs::Path(), &l, &err))
            for (const dw::fs::Entry &e : l) if (e.kind == dw::fs::NodeKind::File && first.isEmpty() && e.name == "readme") first = e.name;
        CHECK(!first.isEmpty() && fw->deleteFiles({dw::ui::DiscWindow::Item(0, dw::fs::Path({first}))}, &err), "/" + first + " deleted: " + err);
        fw->action(Act::ShowDeleted)->trigger();
        QApplication::processEvents();
        CHECK(fw->statusBar()->currentMessage().startsWith("No undelete: UniFLEX keeps nothing of where a removed file's data was"),
              "status: " + fw->statusBar()->currentMessage());
        rows = deletedRows(fw);
        CHECK(rows.size() == 1 && rows[0]->text(0) == first + "  (deleted)" && rows[0]->toolTip(0).startsWith("Deleted: it can't be undeleted: UniFLEX keeps nothing"),
              "its name listed, can't be undeleted: " + (rows.isEmpty() ? QString() : rows[0]->toolTip(0)));
        if (!rows.isEmpty()) {
            const dw::device::Container::Snapshot snap = fw->document()->disc().container()->snapshot();
            choose(fw, rows[0]);
            fw->action(Act::Extract)->trigger();
            CHECK(fw->statusBar()->currentMessage().contains("readme can't be extracted: UniFLEX keeps nothing"),
                  "Extract says why it can't: " + fw->statusBar()->currentMessage());
            fw->action(Act::Undelete)->trigger();
            QApplication::processEvents();
            CHECK(fw->document()->disc().container()->snapshot() == snap, "Undelete refuses it, nothing changed");
        }
        delete fw;
    }

    printf("discs that aren't FLEX\n");
    auto *w2 = new MainWindow;
    CHECK(!w2->openFile(dir + "/os9.dsk") && !w2->hasDisc(), "os9.dsk not opened");
    CHECK(w2->statusBar()->currentMessage().startsWith("Not read as FLEX: it is an OS-9 disc"), "status: " + w2->statusBar()->currentMessage());
    CHECK(!w2->openFile(dir + "/noise.bin") && !w2->hasDisc(), "noise.bin not opened");
    CHECK(w2->statusBar()->currentMessage().startsWith("Not read as FLEX: it isn't a FLEX disc"), "status: " + w2->statusBar()->currentMessage());
    CHECK(w2->openFile(dir + "/bad-chain.dsk") && w2->hasDisc() && w2->readOnlyReason(0) == "the disc has errors (Tools > Check disc)",
          "a damaged disc opens, read-only for its errors");
    CHECK(!w2->action(Act::AddFiles)->isEnabled() && !w2->action(Act::Paste)->isEnabled(), "Add files and Paste greyed on it");
    QTreeWidgetItem *one = rowNamed(w2->pane(), "ONE.TXT");
    CHECK(one && one->toolTip(0).contains("its chain ends"), "the broken file says why: " + (one ? one->toolTip(0) : QString()));
    delete w2;
    delete w;

    printf("Disc information: a volume name holding %%1 and %%2 is shown as it is\n");
    for (const QString preset : {"flex-40x10", "uniflex-ss-sd"}) {
        MainWindow p;
        CHECK(p.newImage(work.path() + "/percent.dsk", preset, "V%1%2", 7, QString(), &err), preset + ": " + err);
        QString text;
        QTimer t;
        QObject::connect(&t, &QTimer::timeout, [&] {
            QWidget *dialog = QApplication::activeModalWidget();
            if (!dialog) return;
            if (auto *shown = dialog->findChild<QTextBrowser *>()) text = shown->toPlainText();
            dialog->close();
        });
        t.start(50);
        dw::ui::DiscWindow::autoAnswer = false;
        QMetaObject::invokeMethod(&p, "discInfo");
        dw::ui::DiscWindow::autoAnswer = true;
        t.stop();
        const bool uniflex = preset.startsWith("uniflex");
        CHECK(text.contains(uniflex ? "Pack name: \"V%1%2\"; file system: none, number 7"
                                    : "Volume: \"V%1%2\", number 7"),
              preset + ": " + text);
        QFile::remove(work.path() + "/percent.dsk");
    }
    printf("New disc image where the file is already\n");
    {
        MainWindow n;
        dw::ui::DiscWindow::autoAnswer = false;
        newImageAsks(&n);
        dw::ui::DiscWindow::autoAnswer = true;
    }
    printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
    return fails ? 1 : 0;
}
