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

#include <diskwrangler/app/appsettings.h>
#include <diskwrangler/app/clock.h>
#include <diskwrangler/ui/uihelpers.h>

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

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
