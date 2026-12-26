// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <memory>
#include <QWidget>

class QCheckBox;
class QColor;
class QComboBox;
class QKeySequenceEdit;
class QPushButton;
class QSlider;
class QSpinBox;

namespace Ui {
class ConfigureInputAdvanced;
}

namespace Core::HID {
class HIDCore;
}

class ConfigureInputAdvanced : public QWidget {
    Q_OBJECT

public:
    explicit ConfigureInputAdvanced(Core::HID::HIDCore& hid_core_, QWidget* parent = nullptr);
    ~ConfigureInputAdvanced() override;

    void ApplyConfiguration();
    void ReloadSwitch2Controls();

signals:
    void CallDebugControllerDialog();
    void CallMouseConfigDialog();
    void CallTouchscreenConfigDialog();
    void CallMotionTouchConfigDialog();
    void CallRingControllerDialog();
    void CallCameraDialog();
    void CallSwitch2ConfigDialog();
    void Switch2QuickSettingChanged();

private:
    void changeEvent(QEvent* event) override;
    void RetranslateUI();
    void UpdateUIEnabled();

    void OnControllerButtonClick(std::size_t player_idx, std::size_t button_idx);

    void LoadConfiguration();

    std::unique_ptr<Ui::ConfigureInputAdvanced> ui;

    std::array<std::array<QColor, 4>, 8> controllers_colors;
    std::array<std::array<QPushButton*, 4>, 8> controllers_color_buttons;
    QComboBox* sw2_scan_mode_combo{};
    QCheckBox* sw2_disable_pc_pointer_check{};
    QComboBox* sw2_pc_cursor_mode_combo{};
    QCheckBox* sw2_pc_click_map_check{};
    QCheckBox* sw2_pc_wasd_check{};
    QKeySequenceEdit* sw2_wasd_up_edit{};
    QKeySequenceEdit* sw2_wasd_down_edit{};
    QKeySequenceEdit* sw2_wasd_left_edit{};
    QKeySequenceEdit* sw2_wasd_right_edit{};
    QSlider* sw2_mouse_sens_slider{};
    QSpinBox* sw2_mouse_sens_spin{};
    QSlider* sw2_liftoff_slider{};
    QSpinBox* sw2_liftoff_spin{};
    QCheckBox* sw2_smoothing_1000hz_check{};
    QComboBox* sw2_stabilizer_combo{};
    QComboBox* sw2_gyro_mode_combo{};
    QCheckBox* sw2_horizon_lock_check{};
    QCheckBox* sw2_djg_check{};
    QSlider* sw2_weak_boost_slider{};
    QSpinBox* sw2_weak_boost_spin{};
    QSlider* sw2_jc2_strength_slider{};
    QSpinBox* sw2_jc2_strength_spin{};
    QSlider* sw2_pro2_strength_slider{};
    QSpinBox* sw2_pro2_strength_spin{};
    QComboBox* sw2_mouse_preset_combo{};
    QSlider* sw2_left_mouse_sens_slider{};
    QSpinBox* sw2_left_mouse_sens_spin{};
    QSlider* sw2_right_mouse_sens_slider{};
    QSpinBox* sw2_right_mouse_sens_spin{};
    QComboBox* sw2_raw_activation_combo{};
    QSpinBox* sw2_raw_timeout_spin{};
    QCheckBox* sw2_raw_spoof_imu_check{};
    QPushButton* sw2_dual_mouse_config_btn{};

    void ApplySwitch2MouseQuickPreset(int preset_index);
    void ApplySwitch2MouseSlotQuickEdits();
    void ReloadSwitch2MouseSlotControls();

    Core::HID::HIDCore& hid_core;
};
