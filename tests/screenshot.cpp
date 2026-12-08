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
// screenshot - renders the window and saves PNGs, for comparing one build's look with another's (as Acorn and CP/M
// Disk Wrangler's screenshot do; series map-flex).
//   screenshot <outdir> <image> [<image> ...]      (images are opened read/write: pass copies)
// Each image is saved as <outdir>/<image file name>.png at a wide (1300px) window, as <image file name>_narrow.png at
// the default size, and its disc map window as <image file name>_map.png (the first file's first sector shown beside
// the map). For the first image every dialog the window opens is also saved, as <outdir>/dialog_<slot>.png, and the
// Edit and View menus as menu_edit.png and menu_view.png. An image whose name starts "deleted" (series undelete) has
// its first file deleted in the window (not saved), and is saved with View > Show deleted files on and the deleted row
// chosen (<name>_deleted.png), the Undelete dialog (dialog_undelete.png), its map with the deleted file's sector shown
// (<name>_map_deleted.png), and its map with a blank free sector shown in a light and a dark palette (the outline of
// the sector shown must show on any colour: <name>_map_free_light.png, <name>_map_free_dark.png).
#include "../src/mainwindow.h"
#include <diskwrangler/ui/discmap.h>
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QMenu>
#include <QMenuBar>
#include <QFileInfo>
#include <QMetaObject>
#include <QTimer>
#include <QTreeWidget>
#include <cstdio>

static void pump() { for (int i = 0; i < 5; ++i) QCoreApplication::processEvents(); }
static void shoot(QWidget *w, const QString &file) {
    pump();
    w->grab().save(file);
    printf("wrote %s\n", qPrintable(file));
}
// The first row with no rows under it (a file), made current, so that a slot acting on the selection has one.
static void selectFirstFile(QTreeWidget *t) {
    QList<QTreeWidgetItem *> q;
    for (int i = 0; i < t->topLevelItemCount(); ++i) q << t->topLevelItem(i);
    while (!q.isEmpty()) {
        QTreeWidgetItem *it = q.takeFirst();
        if (it->childCount() == 0 && it->parent()) { t->setCurrentItem(it); it->setSelected(true); return; }
        for (int i = 0; i < it->childCount(); ++i) q << it->child(i);
    }
}
static QList<QDialog *> shownDialogs() {
    QList<QDialog *> l;
    for (QWidget *w : QApplication::topLevelWidgets())
        if (QDialog *d = qobject_cast<QDialog *>(w)) if (d->isVisible()) l << d;
    return l;
}
static void saveDialog(QWidget *d, const QString &file) {
    QDialog *dlg = qobject_cast<QDialog *>(d);
    d->resize(dlg ? 1120 : 1000, 640);
    pump();
    d->grab().save(file);
    printf("wrote %s\n", qPrintable(file));
    if (dlg) dlg->reject(); else d->close();
}
// Calls the slot and saves the dialog it opens as dialog_<slot>.png, then closes it: a modal one while the slot waits
// for it, one shown without waiting once the slot has returned. false if the slot opened no dialog.
static bool dialogShot(MainWindow &w, const char *slot, const QString &outdir) {
    const QString file = outdir + "/dialog_" + slot + ".png";
    QTimer t;
    t.setInterval(20);
    bool taken = false;
    QObject::connect(&t, &QTimer::timeout, [&] {
        QWidget *d = QApplication::activeModalWidget();
        if (!d || taken) return;
        taken = true;
        saveDialog(d, file);
    });
    const QList<QDialog *> before = shownDialogs();
    t.start();
    QMetaObject::invokeMethod(&w, slot);
    t.stop();
    if (!taken)
        for (QDialog *d : shownDialogs())
            if (!taken && !before.contains(d)) { taken = true; saveDialog(d, file); }
    if (!taken) printf("FAIL: %s opened no dialog\n", slot);
    pump();
    return taken;
}

// The disc map window (Tools > Disc map...), with the first file's first sector shown beside the map.
static bool mapShot(MainWindow &w, const QString &file) {
    QMetaObject::invokeMethod(&w, "showDiscMap");
    pump();
    dw::ui::DiscMapWindow *m = w.discMapWindow();
    if (!m) { printf("FAIL: no disc map window\n"); return false; }
    for (int i = 0; i < m->map().cells.size(); ++i)
        if (m->map().cells[i].use == dw::fs::Use::File) { m->showCell(i); break; }
    m->resize(1100, 640);
    pump();
    m->grab().save(file);
    printf("wrote %s\n", qPrintable(file));
    m->close();
    pump();
    return true;
}

// The menu bar's menu titled title, open, saved.
static void menuShot(MainWindow &w, const QString &title, const QString &file) {
    for (QAction *a : w.menuBar()->actions())
        if (a->menu() && a->text() == title) {
            QMenu *m = a->menu();
            m->popup(w.mapToGlobal(QPoint(20, 20)));
            pump();
            m->grab().save(file);
            printf("wrote %s\n", qPrintable(file));
            m->hide();
            pump();
        }
}

// The deleted row, chosen; the window, the Undelete dialog, the map at its sector; then the outline on a blank free
// sector in a light palette and a dark one.
static bool deletedShots(MainWindow &w, const QString &base, const QString &outdir) {
    using Act = dw::ui::DiscWindow::Act;
    QTreeWidget *t = w.currentPane();
    auto rows = [t] {
        QList<QTreeWidgetItem *> all, q;
        for (int i = 0; i < t->topLevelItemCount(); ++i) q << t->topLevelItem(i);
        while (!q.isEmpty()) {
            QTreeWidgetItem *it = q.takeFirst();
            all << it;
            for (int i = 0; i < it->childCount(); ++i) q << it->child(i);
        }
        return all;
    };
    // the first file with something in it that can be deleted (a protected one is refused: the next)
    dw::ui::PaneRow r;
    QString err;
    QVector<dw::ui::PaneRow> files;               // read before any delete: a delete makes the rows again
    for (QTreeWidgetItem *it : rows()) if (dw::ui::VolumePane::rowOf(it).isFile()) files << dw::ui::VolumePane::rowOf(it);
    for (const dw::ui::PaneRow &f : files) {
        if (r.valid()) break;
        const dw::fs::Volume *v = w.document()->disc().volume(f.mount);
        QVector<dw::fs::Entry> l;
        bool data = false;
        if (v && v->list(f.path.parent(), &l, &err))
            for (const dw::fs::Entry &x : l) data = data || (x.name == f.path.name() && x.size > 0);
        if (data && w.deleteFiles({dw::ui::DiscWindow::Item(f.mount, f.path)}, &err)) r = f;
    }
    if (!r.valid()) { printf("FAIL: no file could be deleted\n"); return false; }
    w.action(Act::ShowDeleted)->trigger();
    pump();
    QTreeWidgetItem *del = nullptr;              // the file just deleted (its name less what the filesystem lost)
    for (QTreeWidgetItem *it : rows()) {
        const dw::ui::PaneRow d = dw::ui::VolumePane::rowOf(it);
        if (!del && d.isDeleted() && d.path.name().endsWith(r.path.name().mid(1)) && it->toolTip(0) == "Deleted: it can be undeleted") del = it;
    }
    if (!del) { printf("FAIL: no deleted row that can be undeleted\n"); return false; }
    t->clearSelection();
    t->setCurrentItem(del, 0, QItemSelectionModel::NoUpdate);
    del->setSelected(true);
    shoot(&w, base + "_deleted.png");
    {
        QTimer tm;
        tm.setInterval(20);
        bool taken = false;
        QObject::connect(&tm, &QTimer::timeout, [&] {
            QWidget *d = QApplication::activeModalWidget();
            if (!d || taken) return;
            taken = true;
            pump();
            d->grab().save(outdir + "/dialog_undelete.png");
            printf("wrote %s\n", qPrintable(outdir + "/dialog_undelete.png"));
            if (QDialog *dlg = qobject_cast<QDialog *>(d)) dlg->reject(); else d->close();
        });
        tm.start();
        w.action(Act::Undelete)->trigger();
        tm.stop();
        if (!taken) { printf("FAIL: Undelete opened no dialog\n"); return false; }
    }
    w.action(Act::DiscMap)->trigger();
    pump();
    dw::ui::DiscMapWindow *m = w.discMapWindow();
    if (!m) { printf("FAIL: no disc map window\n"); return false; }
    m->resize(1100, 640);
    int dcell = -1, fcell = -1;
    for (int i = 0; i < m->map().cells.size(); ++i) {
        if (dcell < 0 && m->map().cells[i].use == dw::fs::Use::Deleted) dcell = i;
        if (fcell < 0 && m->map().cells[i].use == dw::fs::Use::FreeBlank) fcell = i;
    }
    bool ok = dcell >= 0 && fcell >= 0;
    if (dcell >= 0) { m->showCell(dcell); shoot(m, base + "_map_deleted.png"); }
    if (fcell >= 0) {
        m->showCell(fcell);
        shoot(m, base + "_map_free_light.png");
        const QPalette light = QApplication::palette();
        QPalette dark;
        dark.setColor(QPalette::Window, QColor(45, 45, 45));
        dark.setColor(QPalette::WindowText, Qt::white);
        dark.setColor(QPalette::Base, QColor(30, 30, 30));
        dark.setColor(QPalette::AlternateBase, QColor(45, 45, 45));
        dark.setColor(QPalette::Text, Qt::white);
        dark.setColor(QPalette::Button, QColor(45, 45, 45));
        dark.setColor(QPalette::ButtonText, Qt::white);
        dark.setColor(QPalette::Highlight, QColor(42, 130, 218));
        dark.setColor(QPalette::HighlightedText, Qt::black);
        QApplication::setPalette(dark);
        shoot(m, base + "_map_free_dark.png");
        QApplication::setPalette(light);
    }
    if (!ok) printf("FAIL: the map has no deleted or no blank free sector\n");
    m->close();
    pump();
    return ok;
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName("flexdiskwrangler-shots");
    QApplication::setApplicationName("s");
    if (argc < 3) { printf("usage: screenshot <outdir> <image> [<image> ...]\n"); return 2; }
    const QString out = QString::fromLocal8Bit(argv[1]);
    bool ok = true;
    for (int i = 2; i < argc; ++i) {
        MainWindow w;
        w.resize(1300, 560);
        w.show();
        if (!w.openFile(QString::fromLocal8Bit(argv[i]))) { printf("FAIL: %s did not open\n", argv[i]); ok = false; continue; }
        pump();
        const QString base = out + "/" + QFileInfo(QString::fromLocal8Bit(argv[i])).fileName();
        shoot(&w, base + ".png");
        if (i == 2) {
            selectFirstFile(w.pane());
            for (const char *slot : {"newImageDialog", "viewSelected", "editProperties", "discInfo", "about", "clearUnused"})
                ok = dialogShot(w, slot, out) && ok;
            menuShot(w, "&Edit", out + "/menu_edit.png");
            menuShot(w, "&View", out + "/menu_view.png");
        }
        if (QFileInfo(QString::fromLocal8Bit(argv[i])).fileName().startsWith("deleted")) ok = deletedShots(w, base, out) && ok;
        ok = mapShot(w, base + "_map.png") && ok;
        MainWindow n;                            // the default size
        n.show();
        n.openFile(QString::fromLocal8Bit(argv[i]));
        pump();
        shoot(&n, base + "_narrow.png");
    }
    return ok ? 0 : 1;
}
