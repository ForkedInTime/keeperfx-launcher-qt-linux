#pragma once

#include <QDialog>
#include <QStringList>

#include "popupsignalcombobox.h"

namespace Ui {
class SettingsDialog;
}

class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(QWidget *parent = nullptr);
    ~SettingsDialog();

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private slots:
    void onOpenConfigButtonClicked();
    void onResolutionChanged(int index);
    void on_pushButtonShowLauncherParams_clicked();

private:
    QString legacyRowEntry(bool frontend, int row) const;
    QString legacyResolutionsToSave(bool frontend) const;
    Ui::SettingsDialog *ui;

    bool settingHasChanged = false;

    void loadSettings();
    void saveSettings();
    void restoreSettings();
    void cancel();

    void addSettingsChangedHandler();

    PopupSignalComboBox *popupComboBoxMonitorDisplay;
    void setupDisplayMonitorDropdown();

    QList<QWidget *> monitorNumberOverlays;
    void showMonitorNumberOverlays();
    void hideMonitorNumberOverlays();

    QStringList hiddenStartupScreens;

    void sortLanguageComboBox(QComboBox *comboBox);

    void showCustomResolutionDialog(QComboBox *sourceCombo);
    void addCustomResolution(int width, int height, QComboBox *sourceCombo);
    void updateResolutionRows();
    QStringList resolutionsPastRows; // RESOLUTION's sizes after the three rows'
    QStringList legacyIngameRes;     // INGAME_RES's entries as loaded, on an engine without DISPLAY_MODE
    QStringList legacyFrontendRes;   // FRONTEND_RES's
    bool legacyRowPicked[2][3] = {}; // [0] in-game, [1] front end: a row the player picked something in

    void switchContainerLayout(QWidget *container, bool useHorizontal);
    void updateResponsiveLayouts();
    bool initialSizeFitted = false;
};
