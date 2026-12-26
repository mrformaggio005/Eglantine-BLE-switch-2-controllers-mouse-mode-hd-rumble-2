// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <memory>

#include <QKeyEvent>
#include <QList>
#include <QWidget>

namespace Core {
class System;
}

class QCheckBox;
class QComboBox;
class QFrame;
class QGroupBox;
class QLabel;
class QPushButton;
class QSlider;
class QString;
class QTimer;

class ConfigureInputAdvanced;
class ConfigureInputPlayer;

class InputProfiles;

namespace InputCommon {
class InputSubsystem;
}

namespace Ui {
class ConfigureInput;
}

void OnDockedModeChanged(bool last_state, bool new_state, Core::System& system);

class ConfigureInput : public QWidget {
    Q_OBJECT

public:
    explicit ConfigureInput(Core::System& system_, QWidget* parent = nullptr);
    ~ConfigureInput() override;

    void Initialize(InputCommon::InputSubsystem* input_subsystem_, std::size_t max_players = 8);

    void ApplyConfiguration();

    QList<QWidget*> GetSubTabs() const;

private:
    void changeEvent(QEvent* event) override;
    void RetranslateUI();
    void ClearAll();

    void UpdateDockedState(bool is_handheld);
    void UpdateAllInputDevices();
    void UpdateAllInputProfiles(std::size_t player_index);
    void PropagatePlayerNumberChanged(size_t player_index, bool checked,
                                      bool reconnect_current = false);

    void LoadConfiguration();
    void LoadPlayerControllerIndices();

    void RestoreDefaults();
    void SetupSwitch2QuickControls();
    void LoadSwitch2QuickControls();
    void ApplySwitch2QuickControls();
    void RefreshSwitch2QuickStatus();

    std::unique_ptr<Ui::ConfigureInput> ui;

    std::unique_ptr<InputProfiles> profiles;

    std::array<ConfigureInputPlayer*, 8> player_controllers{};
    std::array<QWidget*, 8> player_tabs{};
    std::array<QCheckBox*, 8> connected_controller_checkboxes{};
    ConfigureInputAdvanced* advanced = nullptr;

    QGroupBox* sw2_quick_group{};
    QLabel* sw2_status_label{};
    QLabel* sw2_scanner_badge{};
    QPushButton* sw2_scan_toggle_btn{};
    QPushButton* sw2_help_toggle_btn{};
    QPushButton* sw2_join_split_btn{};
    QFrame* sw2_help_panel{};
    QLabel* sw2_help_step1_label{};
    QLabel* sw2_help_step2_label{};
    QPushButton* sw2_help_scan_btn{};
    QLabel* sw2_help_step3_label{};
    QLabel* sw2_help_jc_l_label{};
    QLabel* sw2_help_jc_r_label{};
    QLabel* sw2_help_pro_label{};
    QLabel* sw2_help_radio_label{};
    QLabel* sw2_help_troubleshoot_label{};
    bool sw2_saw_active_scan{false};
    bool sw2_scan_timed_out_empty{false};
    QCheckBox* sw2_mouse_enable_check{};
    QCheckBox* sw2_disable_pc_pointer_check{};
    QComboBox* sw2_mouse_source_combo{};
    QComboBox* sw2_mouse_hand_combo{};
    QSlider* sw2_mouse_sens_slider{};
    QLabel* sw2_mouse_sens_label{};
    QPushButton* sw2_dual_mouse_btn{};
    QComboBox* sw2_gl_combo{};
    QComboBox* sw2_gr_combo{};
    QComboBox* sw2_c_combo{};
    struct Sw2FinderTile {
        QPushButton* btn{};
        QPushButton* ring_btn{};
        QTimer* hold_timer{};
        bool has_slot{false};
        std::uint32_t slot{0};
        bool holding{false};
    };
    std::array<Sw2FinderTile, 3> sw2_finder_tiles{};
    QLabel* sw2_find_hint_label{};
    QTimer* sw2_status_timer{};

    Core::System& system;
};
