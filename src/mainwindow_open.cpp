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

namespace {
// The New disc image dialog: a shape, the disc's name and number, and a boot loader. The fields follow the shape: a
// FLEX disc's volume name and number and boot loader, a UniFLEX disc's pack name and file system number (and no
// loader: UniFLEX's bootstrap is TSC's code too, and a new disc has none).
class NewDiscDialog : public QDialog {
public:
    explicit NewDiscDialog(QWidget *parent);
    QString shapeId() const { return m_shape->currentData().toString(); }
    QString name() const { return m_name->text(); }
    int number() const { return m_number->value(); }
    QString bootSource() const { return m_boot->text().trimmed(); }

private:
    void follow();
    void browse();

    QFormLayout *m_form;
    QComboBox *m_shape;
    QLineEdit *m_name, *m_boot;
    QSpinBox *m_number;
    QPushButton *m_browse;
    QLabel *m_note;
};

bool isUniflex(const dw::fs::Preset *p) { return p && p->fsId == "uniflex"; }
} // namespace

NewDiscDialog::NewDiscDialog(QWidget *parent) : QDialog(parent) {
    const AppSettings st;
    setWindowTitle("New disc image");
    m_form = new QFormLayout;
    m_shape = new QComboBox;
    const QVector<dw::fs::Preset> ps = Flex::presets();
    for (const dw::fs::Preset &p : ps) m_shape->addItem(p.name, p.id);
    const int was = m_shape->findData(st.value("newPreset", "flex-40x10").toString());
    if (was >= 0) m_shape->setCurrentIndex(was);
    m_name = new QLineEdit;
    m_name->setMaxLength(Flex::VolumeNameLength);
    m_number = new QSpinBox;
    m_number->setRange(0, 65535);
    m_boot = new QLineEdit(st.value("bootSource").toString());
    m_boot->setPlaceholderText("none");
    m_browse = new QPushButton("Browse...");
    auto *bootRow = new QHBoxLayout;
    bootRow->addWidget(m_boot);
    bootRow->addWidget(m_browse);
    connect(m_browse, &QPushButton::clicked, this, [this] { browse(); });
    m_form->addRow("Shape", m_shape);
    m_form->addRow("Volume name", m_name);
    m_form->addRow("Volume number", m_number);
    m_form->addRow("Boot loader from", bootRow);
    m_note = new QLabel;
    m_note->setWordWrap(true);
    connect(m_shape, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { follow(); });
    follow();
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *lay = new QVBoxLayout(this);
    lay->addLayout(m_form);
    lay->addWidget(m_note);
    lay->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void NewDiscDialog::browse() {
    const QString filter = "FLEX disc images (" + dw::anyCase("*.dsk *.flx *.img *.imd *.td0") + ");;All files (*)";
    const QString p = QFileDialog::getOpenFileName(this, "Copy the boot loader from a FLEX disc image",
                                                   QFileInfo(m_boot->text()).absolutePath(), filter);
    if (!p.isEmpty()) m_boot->setText(p);
}

void NewDiscDialog::follow() {
    const bool uf = isUniflex(Flex::findPreset(shapeId()));
    m_name->setMaxLength(uf ? UniFlex::NameLength : Flex::VolumeNameLength);
    const auto label = [this](QWidget *field, const QString &text) {
        if (auto *l = qobject_cast<QLabel *>(m_form->labelForField(field))) l->setText(text);
    };
    label(m_name, uf ? "Pack name" : "Volume name");
    label(m_number, uf ? "File system number" : "Volume number");
    m_boot->setEnabled(!uf);
    m_browse->setEnabled(!uf);
    m_note->setText(uf ? "Laid out as TSC's UniFLEX formatter lays a disc out: a 33rd of the disc for fdns, the root "
                         "and /.badblocks, no swap space. Block 0, where the formatter puts UniFLEX's bootstrap, is left "
                         "empty."
                       : "Laid out as FLEX's NEWDISK lays a disc out. FLEX's boot loader is TSC's code, so it is copied "
                         "from a FLEX disc you have (track 0, sectors 1 and 2); without one the disc works under FLEX but "
                         "doesn't start it. Link the loader once FLEX.SYS is on the disc (Tools > Link boot loader to "
                         "file).");
}

// Asks for the new disc's file. The kind comes from the filter chosen, never the name typed (as Save As); raw first, as
// before. Empty: cancelled.
QString MainWindow::askNewFile(const dw::fs::Preset *shape, const QString &name, dw::device::Kind *kind) {
    using dw::device::Kind;
    const bool uf = isUniflex(shape);
    const QString raw = (uf ? "Raw UniFLEX image (" : "Raw FLEX image (") + dw::anyCase("*.dsk *.flx *.img") + ")";
    const QString imd = "ImageDisk (*.imd)", edsk = "Extended DSK image (*.dsk)", sdsk = "Standard DSK image (*.dsk)";
    QStringList filters{raw};
    if (shape && shape->containers.contains("imd")) filters << imd;
    if (shape && shape->containers.contains("edsk")) filters << edsk;
    if (shape && shape->containers.contains("dsk")) filters << sdsk;
    const QString typed = name.trimmed().toLower();
    const QString base = typed.isEmpty() ? QString(uf ? "uniflex" : "flex") : typed;
    QString filter = raw;
    const QString p = QFileDialog::getSaveFileName(this, "New disc image",
                                                   AppSettings().value("lastDir").toString() + "/" + base + ".dsk",
                                                   filters.join(";;"), &filter);
    *kind = filter == imd ? Kind::Imd : filter == edsk ? Kind::Edsk : filter == sdsk ? Kind::Dsk : Kind::Raw;
    return p.isEmpty() ? p : withExtension("New disc image", p, filter == imd ? "imd" : "dsk");
}

// File > New disc image: a shape of the sample discs, the volume name and number, and a boot loader copied from a disc
// the user has (none: the disc reads and writes under FLEX but doesn't start it). FLEX's own loaders are TSC's code,
// so the program carries none.
void MainWindow::newImageDialog() {
    NewDiscDialog d(this);
    if (d.exec() != QDialog::Accepted) return;
    AppSettings st;
    st.setValue("newPreset", d.shapeId());
    st.setValue("bootSource", d.bootSource());
    const dw::fs::Preset *shape = Flex::findPreset(d.shapeId());
    dw::device::Kind kind = dw::device::Kind::Raw;
    const QString p = askNewFile(shape, d.name(), &kind);
    if (p.isEmpty()) return;
    st.setValue("lastDir", QFileInfo(p).absolutePath());
    QString err;
    if (!newImage(p, d.shapeId(), d.name(), d.number(), isUniflex(shape) ? QString() : d.bootSource(), &err, kind))
        message("New disc image", err);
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
