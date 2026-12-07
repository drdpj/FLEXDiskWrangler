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
// the map). For the first image every dialog the window opens is also saved, as <outdir>/dialog_<slot>.png.
#include "../src/mainwindow.h"
#include <diskwrangler/ui/discmap.h>
#include <QApplication>
#include <QDialog>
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
        }
        ok = mapShot(w, base + "_map.png") && ok;
        MainWindow n;                            // the default size
        n.show();
        n.openFile(QString::fromLocal8Bit(argv[i]));
        pump();
        shoot(&n, base + "_narrow.png");
    }
    return ok ? 0 : 1;
}
