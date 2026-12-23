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
// mainwindow.h - FLEX Disk Wrangler's window, on DiskWranglerCore's window kit (dw::ui::DiscWindow) over a
// Flex::OpenedDisc. The kit does the rows, the selection, the title, Save / Save As / Revert / Close, Extract,
// Properties' plumbing, Check and opening; this class fills its hooks with FLEX's words, columns and dialogs. Menus,
// the button bar and the context menu keep the family's order (CP/M Disk Wrangler's AGENTS.md, "The window").
// Two panes, one shown at a time (no tabs): "flex" (a flat list) and "uniflex" (the tree of a UniFLEX disc, read-only
// in series uniflex-1: the items that change a disc are greyed out, with the reason in the status line).
#pragma once

#include <diskwrangler/ui/discwindow.h>

#include "flexvolume.h"

class QAction;
class QVBoxLayout;

// The file list: the kit's pane, dragging files out (the retro-files format, written only when a target asks), taking
// dropped disc images in a window with no disc, and files dropped on a disc that can be written.
class FlexPane : public dw::ui::VolumePane {
    Q_OBJECT
public:
    explicit FlexPane(QWidget *parent = nullptr);
    QMimeData *makeMime(const QList<QTreeWidgetItem *> &items) const override;
protected:
    DropRules dropRules() const override;
    void startDrag(Qt::DropActions supported) override;
    void dragMoveEvent(QDragMoveEvent *e) override;     // the folder a drop will land in made current, as Acorn's
};

class MainWindow : public dw::ui::DiscWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    static MainWindow *byId(quint64 id);

    Flex::OpenedDisc *document() const override { return const_cast<Flex::OpenedDisc *>(&m_doc); }
    dw::app::AppInfo appInfo() const override;
    bool hasDisc() const { return m_doc.disk() != nullptr || m_doc.uniflex() != nullptr; }   // a FLEX or UniFLEX disc
    bool hasFlex() const { return m_doc.disk() != nullptr; }
    bool hasUniflex() const { return m_doc.uniflex() != nullptr; }
    // What a drag, Copy and View take from the disc.
    dw::DragSpec dragSpec() const;
    using DiscWindow::writable;
    using DiscWindow::readOnlyReason;

    void openDialog() override;
    void viewSelected() override;
    void copySelected() override;
    void about() override;
    void newImageDialog() override;
    void addFilesDialog() override;
    void paste() override;
    void renameSelected() override;
    void newDirectory() override;

    // What the dialogs do, for them and the tests. newImage: a blank disc (Flex::createBlank) at path, its boot loader
    // copied from bootSource if one is named, opened in this window (or a new one if this one has a disc). The others
    // change the open disc in one transaction each.
    bool newImage(const QString &path, const QString &presetId, const QString &name, int number, const QString &bootSource, QString *err,
                  dw::device::Kind kind = dw::device::Kind::Raw);
    bool renameFile(const Item &item, const QString &newName, QString *err);
    // A UniFLEX directory made in dir (the root: an empty path).
    bool makeDirectory(const dw::fs::Path &dir, const QString &name, QString *err);
    // The boot loader of another FLEX disc copied in (sectors 1 and 2), linked to FLEX.SYS if this disc has one, else
    // left unlinked; *done says which.
    bool copyBootLoader(const QString &image, QString *done, QString *err);
    // LINK: the boot loader pointed at a file's first sector.
    bool linkBootLoader(const Item &item, QString *err);
    // Host files and retro-files JSON copied in: to dir on a UniFLEX disc (by default the selected directory, or the
    // selected file's), always to the one directory of a FLEX disc.
    void importPaths(const QStringList &paths);
    void importPaths(const QStringList &paths, const dw::fs::Path &dir);
    void importJson(const QByteArray &json);
    void importJson(const QByteArray &json, const dw::fs::Path &dir);
    // Items dragged from a window of this program (fromWindow: its id) and dropped on dir: moved within this UniFLEX
    // disc (moveItems), copied from any other window.
    void dropItems(quint64 fromWindow, const QVector<Item> &items, const dw::fs::Path &dir);
    // UniFLEX: the items moved into dir in one transaction (all or none); *moved: how many (those already there stay).
    bool moveItems(const QVector<Item> &items, const dw::fs::Path &dir, int *moved, QString *err);
    // A drag's DW_MIME_ITEMS: the source window and its items.
    static QByteArray itemsPayload(quint64 window, const QVector<Item> &items);
    static bool readItemsPayload(const QByteArray &payload, quint64 *window, QVector<Item> *items);
    // Where a drop on a row goes: its directory (a file's: its parent); no row, or a FLEX disc: the root.
    dw::fs::Path dropTarget(QTreeWidgetItem *row) const;
    // Where copied-in files go for a row of the pane (null: the current row).
    dw::fs::Path importTarget(QTreeWidgetItem *row = nullptr) const;

protected:
    ActionSpec actionSpec(Act a) const override;
    QStringList paneGroups() const override { return {"flex", "uniflex"}; }
    bool paneShown(const QString &group) const override { return (group == "uniflex") == hasUniflex(); }
    dw::ui::PaneLayout paneLayout(const QString &group) const override;
    dw::ui::VolumePane *createPane(const QString &group) override;
    QList<QAction *> contextActions() const override;
    QString rootLabel(int mount) const override;
    void decorateRow(QTreeWidgetItem *row, int mount, const dw::fs::Path &path, const dw::fs::Entry *entry) const override;
    QStringList statusVariants() const override;
    void updateActions() override;
    bool keepBackup() const override;
    bool askSaveAs(QString *path, dw::device::Kind *kind) override;
    bool afterSaveAs(const QString &path, QString *err) override;
    std::shared_ptr<dw::xfer::HostPolicy> hostPolicy(const QVector<dw::TransferItem> &items) const override;
    bool propertiesEditor(const QVector<Item> &items, PropertiesEdit *edit) override;
    bool volumeEditor(int mount, const QString &key, VolumeEdit *edit) override;
    bool dropOpensFiles() const override { return !hasDisc(); }
    void droppedOnDisc(dw::ui::VolumePane *pane, QTreeWidgetItem *target, const QStringList &paths) override;
    bool detectImage(const QString &path, int force, dw::fs::Verdict *verdict) override;
    bool openDocument(const QString &path, const dw::fs::Verdict &verdict, const dw::fs::Candidate *pick, int force) override;
    void openStopped() override;
    void afterOpen(const QString &path) override;
    dw::ui::DiscWindow *createWindow() override { return makeWindow<MainWindow>(); }

private slots:
    void discInfo();
    void copyBootLoaderDialog();
    void linkBootLoaderSelected();

private:
    bool uniflexProperties(const QVector<Item> &items, PropertiesEdit *edit);
    QStringList uniflexFacts(const QVector<Item> &items, QVector<Item> *found, QVector<UniFlex::Fdn> *fdns) const;
    bool acceptEdit(QDialog *d, QVBoxLayout *lay, bool canWrite);
    bool uniflexVolume(VolumeEdit *edit);
    void uniflexInfo();
    void makeFileMenu();                              // the parts of the constructor
    void makeEditMenu();
    void makeToolsMenu();
    void connectPane(dw::ui::VolumePane *p);
    QString askNewFile(const dw::fs::Preset *shape, const QString &name, dw::device::Kind *kind);
    static QString containerLine(const dw::device::Container &c);     // Disc information's line for the image file
    void decorateUniflexRow(QTreeWidgetItem *row, const dw::fs::Entry &e) const;
    Flex::OpenedDisc m_doc;
    QString m_notFlex;                 // why the open file wasn't read (the status line says it)
    QAction *m_actCheck = nullptr, *m_actInfo = nullptr, *m_actLabel = nullptr, *m_optBackup = nullptr;
    QAction *m_actBoot = nullptr, *m_actLink = nullptr;
};
