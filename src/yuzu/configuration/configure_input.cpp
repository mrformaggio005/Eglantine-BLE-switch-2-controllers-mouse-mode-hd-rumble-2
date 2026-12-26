// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <memory>
#include <thread>

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "common/joycon2_mouse.h"
#include "common/settings.h"
#include "common/settings_enums.h"
#include "core/core.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/am/applet_manager.h"
#include "core/hle/service/sm/sm.h"
#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
#include "input_common/drivers/switch2_native.h"
#include "sw2_input_bridge.h"
#endif
#include "qt_common/qt_compat.h"
#include "ui_configure_input.h"
#include "ui_configure_input_advanced.h"
#include "ui_configure_input_player.h"
#include "yuzu/configuration/configure_camera.h"
#include "yuzu/configuration/configure_debug_controller.h"
#include "yuzu/configuration/configure_input.h"
#include "yuzu/configuration/configure_input_advanced.h"
#include "yuzu/configuration/configure_input_player.h"
#include "yuzu/configuration/configure_switch2_mouse.h"
#include "yuzu/configuration/configure_motion_touch.h"
#include "yuzu/configuration/configure_ringcon.h"
#include "yuzu/configuration/configure_switch2.h"
#include "yuzu/configuration/configure_touchscreen_advanced.h"
#include "yuzu/configuration/configure_vibration.h"
#include "yuzu/configuration/input_profiles.h"

namespace {
template <typename Dialog, typename... Args>
void CallConfigureDialog(ConfigureInput& parent, Args&&... args) {
    Dialog dialog(&parent, std::forward<Args>(args)...);

    const auto res = dialog.exec();
    if (res == QDialog::Accepted) {
        dialog.ApplyConfiguration();
    }
}
}

void OnDockedModeChanged(bool last_state, bool new_state, Core::System& system) {
    if (last_state == new_state) {
        return;
    }

    if (!system.IsPoweredOn()) {
        return;
    }

    system.GetAppletManager().OperationModeChanged();
}

ConfigureInput::ConfigureInput(Core::System& system_, QWidget* parent)
    : QWidget(parent), ui(std::make_unique<Ui::ConfigureInput>()),
      profiles(std::make_unique<InputProfiles>()), system{system_} {
    ui->setupUi(this);
}

ConfigureInput::~ConfigureInput() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::StopSwitch2Finder();
#endif
}

void ConfigureInput::Initialize(InputCommon::InputSubsystem* input_subsystem,
                                std::size_t max_players) {
    const bool is_powered_on = system.IsPoweredOn();
    auto& hid_core = system.HIDCore();
    player_controllers = {
        new ConfigureInputPlayer(this, 0, ui->consoleInputSettings, input_subsystem, profiles.get(),
                                 hid_core, is_powered_on),
        new ConfigureInputPlayer(this, 1, ui->consoleInputSettings, input_subsystem, profiles.get(),
                                 hid_core, is_powered_on),
        new ConfigureInputPlayer(this, 2, ui->consoleInputSettings, input_subsystem, profiles.get(),
                                 hid_core, is_powered_on),
        new ConfigureInputPlayer(this, 3, ui->consoleInputSettings, input_subsystem, profiles.get(),
                                 hid_core, is_powered_on),
        new ConfigureInputPlayer(this, 4, ui->consoleInputSettings, input_subsystem, profiles.get(),
                                 hid_core, is_powered_on),
        new ConfigureInputPlayer(this, 5, ui->consoleInputSettings, input_subsystem, profiles.get(),
                                 hid_core, is_powered_on),
        new ConfigureInputPlayer(this, 6, ui->consoleInputSettings, input_subsystem, profiles.get(),
                                 hid_core, is_powered_on),
        new ConfigureInputPlayer(this, 7, ui->consoleInputSettings, input_subsystem, profiles.get(),
                                 hid_core, is_powered_on),
    };

    player_tabs = {
        ui->tabPlayer1, ui->tabPlayer2, ui->tabPlayer3, ui->tabPlayer4,
        ui->tabPlayer5, ui->tabPlayer6, ui->tabPlayer7, ui->tabPlayer8,
    };

    connected_controller_checkboxes = {
        ui->checkboxPlayer1Connected, ui->checkboxPlayer2Connected, ui->checkboxPlayer3Connected,
        ui->checkboxPlayer4Connected, ui->checkboxPlayer5Connected, ui->checkboxPlayer6Connected,
        ui->checkboxPlayer7Connected, ui->checkboxPlayer8Connected,
    };

    std::array<QLabel*, 8> connected_controller_labels = {
        ui->label,   ui->label_3, ui->label_4, ui->label_5,
        ui->label_6, ui->label_7, ui->label_8, ui->label_9,
    };

    for (std::size_t i = 0; i < player_tabs.size(); ++i) {
        QHBoxLayout* tab_layout = new QHBoxLayout(player_tabs[i]);
        tab_layout->addWidget(player_controllers[i]);
        connect(player_controllers[i], &ConfigureInputPlayer::Connected, [this, i](bool checked) {
            if (connected_controller_checkboxes[i]->isChecked() != checked) {
                PropagatePlayerNumberChanged(i, checked);
            }
        });
        connect(connected_controller_checkboxes[i], &QCheckBox::clicked, [this, i](bool checked) {
            const bool reconnect_first = !checked &&
                                         i < connected_controller_checkboxes.size() - 1 &&
                                         connected_controller_checkboxes[i + 1]->isChecked();

            PropagatePlayerNumberChanged(i, checked, reconnect_first);
        });
        connect(player_controllers[i], &ConfigureInputPlayer::RefreshInputDevices, this,
                &ConfigureInput::UpdateAllInputDevices);
        connect(player_controllers[i], &ConfigureInputPlayer::RefreshInputProfiles, this,
                &ConfigureInput::UpdateAllInputProfiles, Qt::QueuedConnection);
        connect(connected_controller_checkboxes[i], &QCheckBox::STATE_CHANGED,
                [this, i](int state) {
                    player_controllers[i]->ConnectPlayer(state == Qt::Checked);
                });

        if (i >= max_players) {
            ui->tabWidget->removeTab(static_cast<int>(max_players));
            connected_controller_checkboxes[i]->hide();
            connected_controller_labels[i]->hide();
        }
    }
    connect(player_controllers[0], &ConfigureInputPlayer::HandheldStateChanged,
            [this](bool is_handheld) { UpdateDockedState(is_handheld); });
    connect(player_controllers[0], &ConfigureInputPlayer::Switch2ExtraButtonsChanged, this,
            [this] { LoadSwitch2QuickControls(); });

    advanced = new ConfigureInputAdvanced(hid_core, this);

    QHBoxLayout* advancedLayout = new QHBoxLayout(ui->tabAdvanced);
    advancedLayout->addWidget(advanced);

    connect(advanced, &ConfigureInputAdvanced::CallDebugControllerDialog,
            [this, input_subsystem, &hid_core, is_powered_on] {
                CallConfigureDialog<ConfigureDebugController>(
                    *this, input_subsystem, profiles.get(), hid_core, is_powered_on);
            });
    connect(advanced, &ConfigureInputAdvanced::CallTouchscreenConfigDialog,
            [this] { CallConfigureDialog<ConfigureTouchscreenAdvanced>(*this); });
    connect(advanced, &ConfigureInputAdvanced::CallMotionTouchConfigDialog,
            [this, input_subsystem] {
                CallConfigureDialog<ConfigureMotionTouch>(*this, input_subsystem);
            });
    connect(advanced, &ConfigureInputAdvanced::CallRingControllerDialog,
            [this, input_subsystem, &hid_core] {
                CallConfigureDialog<ConfigureRingController>(*this, input_subsystem, hid_core);
            });
    connect(advanced, &ConfigureInputAdvanced::CallCameraDialog, [this, input_subsystem] {
        CallConfigureDialog<ConfigureCamera>(*this, input_subsystem);
    });
    connect(advanced, &ConfigureInputAdvanced::CallSwitch2ConfigDialog, [this, &hid_core] {
        CallConfigureDialog<ConfigureSwitch2>(*this, hid_core);
        LoadSwitch2QuickControls();
        if (player_controllers[0] != nullptr) {
            player_controllers[0]->ReloadSwitch2ExtraButtons();
        }
        advanced->ReloadSwitch2Controls();
    });
    connect(advanced, &ConfigureInputAdvanced::Switch2QuickSettingChanged, this,
            [this] { LoadSwitch2QuickControls(); });

    connect(ui->vibrationButton, &QPushButton::clicked,
            [this, &hid_core] { CallConfigureDialog<ConfigureVibration>(*this, hid_core); });

    connect(ui->motionButton, &QPushButton::clicked, [this, input_subsystem] {
        CallConfigureDialog<ConfigureMotionTouch>(*this, input_subsystem);
    });

    connect(ui->buttonClearAll, &QPushButton::clicked, [this] { ClearAll(); });
    connect(ui->buttonRestoreDefaults, &QPushButton::clicked, [this] { RestoreDefaults(); });

    SetupSwitch2QuickControls();

    RetranslateUI();
    LoadConfiguration();
}

void ConfigureInput::SetupSwitch2QuickControls() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    sw2_quick_group = new QGroupBox(tr("Switch 2 Controllers"), this);
    sw2_quick_group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* outer = new QVBoxLayout(sw2_quick_group);
    outer->setContentsMargins(8, 6, 8, 6);
    outer->setSpacing(4);

    auto* row1 = new QHBoxLayout;
    row1->setSpacing(6);
    sw2_status_label = new QLabel(tr("No Switch 2 controllers connected"), sw2_quick_group);
    sw2_status_label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    sw2_scanner_badge = new QLabel(tr("Scanner: Idle (Radio Free)"), sw2_quick_group);
    sw2_scan_toggle_btn = new QPushButton(tr("Start Scanning"), sw2_quick_group);
    sw2_help_toggle_btn = new QPushButton(tr("? Pairing Help"), sw2_quick_group);
    sw2_help_toggle_btn->setCheckable(true);
    sw2_help_toggle_btn->setChecked(false);
    sw2_help_toggle_btn->setToolTip(
        tr("Show or hide the live interactive Switch 2 first-time pairing checklist."));
    sw2_join_split_btn = new QPushButton(tr("Join / Split Pair"), sw2_quick_group);
    row1->addWidget(sw2_status_label, 1);
    row1->addWidget(sw2_scanner_badge);
    row1->addWidget(sw2_scan_toggle_btn);
    row1->addWidget(sw2_help_toggle_btn);
    row1->addWidget(sw2_join_split_btn);
    outer->addLayout(row1);

    sw2_help_panel = new QFrame(sw2_quick_group);
    sw2_help_panel->setFrameShape(QFrame::StyledPanel);
    sw2_help_panel->setFrameShadow(QFrame::Plain);
    sw2_help_panel->setVisible(false);
    auto* help_layout = new QVBoxLayout(sw2_help_panel);
    help_layout->setContentsMargins(10, 8, 10, 8);
    help_layout->setSpacing(4);

    auto* help_head = new QHBoxLayout;
    help_head->setSpacing(6);
    auto* help_title =
        new QLabel(tr("<b>Switch 2 First-Time Pairing Guide (Live)</b>"), sw2_help_panel);
    auto* help_dismiss_btn = new QToolButton(sw2_help_panel);
    help_dismiss_btn->setText(QStringLiteral("×"));
    help_dismiss_btn->setToolTip(tr("Dismiss pairing guide"));
    help_dismiss_btn->setAutoRaise(true);
    help_head->addWidget(help_title, 1);
    help_head->addWidget(help_dismiss_btn);
    help_layout->addLayout(help_head);

    sw2_help_step1_label = new QLabel(
        tr("1. Turn ON OS Bluetooth, but do NOT pair in OS Bluetooth Settings (Windows Settings "
           "hijacks bondless BLE until the controller is removed there)."),
        sw2_help_panel);
    sw2_help_step1_label->setWordWrap(true);
    help_layout->addWidget(sw2_help_step1_label);

    auto* step2_row = new QHBoxLayout;
    step2_row->setSpacing(8);
    sw2_help_step2_label = new QLabel(
        tr("2. Click \"Scan / Add Controller\" to open a 30 s scan window."), sw2_help_panel);
    sw2_help_step2_label->setWordWrap(true);
    sw2_help_scan_btn = new QPushButton(tr("Start Scan"), sw2_help_panel);
    step2_row->addWidget(sw2_help_step2_label, 1);
    step2_row->addWidget(sw2_help_scan_btn);
    help_layout->addLayout(step2_row);

    sw2_help_step3_label = new QLabel(
        tr("3. Hold the small circular SYNC button on the side rail of Joy-Con 2 (L) and "
           "Joy-Con 2 (R) — or the top edge of Pro Controller 2 — until LEDs flash back and forth."),
        sw2_help_panel);
    sw2_help_step3_label->setWordWrap(true);
    help_layout->addWidget(sw2_help_step3_label);

    auto* status_row = new QHBoxLayout;
    status_row->setSpacing(12);
    sw2_help_jc_l_label = new QLabel(tr("○ Joy-Con 2 (L) waiting..."), sw2_help_panel);
    sw2_help_jc_r_label = new QLabel(tr("○ Joy-Con 2 (R) waiting..."), sw2_help_panel);
    sw2_help_pro_label = new QLabel(sw2_help_panel);
    sw2_help_pro_label->setVisible(false);
    sw2_help_radio_label = new QLabel(tr("○ Scanner: Idle"), sw2_help_panel);
    status_row->addWidget(sw2_help_jc_l_label);
    status_row->addWidget(sw2_help_jc_r_label);
    status_row->addWidget(sw2_help_pro_label);
    status_row->addWidget(sw2_help_radio_label);
    status_row->addStretch(1);
    help_layout->addLayout(status_row);

    auto* help_reconnect_note = new QLabel(
        tr("<i>Next time, simply press any button on your controller to reconnect without holding "
           "SYNC.</i>"),
        sw2_help_panel);
    help_reconnect_note->setWordWrap(true);
    help_layout->addWidget(help_reconnect_note);

    sw2_help_troubleshoot_label = new QLabel(sw2_help_panel);
    sw2_help_troubleshoot_label->setWordWrap(true);
    sw2_help_troubleshoot_label->setVisible(false);
    help_layout->addWidget(sw2_help_troubleshoot_label);

    outer->addWidget(sw2_help_panel);

    connect(sw2_help_toggle_btn, &QPushButton::toggled, this, [this](bool open) {
        if (sw2_help_panel != nullptr) {
            sw2_help_panel->setVisible(open);
            if (open) {
                RefreshSwitch2QuickStatus();
            }
        }
    });
    connect(help_dismiss_btn, &QToolButton::clicked, this,
            [this] { sw2_help_toggle_btn->setChecked(false); });
    connect(sw2_help_scan_btn, &QPushButton::clicked, this,
            [this] { sw2_scan_toggle_btn->click(); });

    auto* row2 = new QHBoxLayout;
    row2->setSpacing(6);
    sw2_mouse_enable_check = new QCheckBox(tr("Joy-Con 2 Mouse"), sw2_quick_group);
    sw2_mouse_source_combo = new QComboBox(sw2_quick_group);
    sw2_mouse_source_combo->addItems({tr("Auto: Joy-Con 2 -> PC Fallback"),
                                      tr("Physical Joy-Con 2 Only"),
                                      tr("PC Mouse Emulation Only"), tr("Off")});
    sw2_mouse_hand_combo = new QComboBox(sw2_quick_group);
    PopulateSwitch2MouseHandOverride(sw2_mouse_hand_combo);
    row2->addWidget(sw2_mouse_enable_check);
    row2->addWidget(new QLabel(tr("Mouse Source:"), sw2_quick_group));
    row2->addWidget(sw2_mouse_source_combo, 1);
    row2->addWidget(new QLabel(tr("Hand:"), sw2_quick_group));
    row2->addWidget(sw2_mouse_hand_combo, 1);
    sw2_dual_mouse_btn = new QPushButton(tr("Dual / Hybrid Mouse..."), sw2_quick_group);
    sw2_dual_mouse_btn->setToolTip(
        tr("Configure independent Dual PC Mice (Raw Input) and Hybrid Joy-Con 1 + PC Mouse "
           "per-hand settings for Players 1–4"));
    row2->addWidget(sw2_dual_mouse_btn);
    outer->addLayout(row2);

    auto* row2b = new QHBoxLayout;
    row2b->setSpacing(6);
    sw2_disable_pc_pointer_check =
        new QCheckBox(tr("Disable PC Mouse / Laptop Trackpad Pointer Control"), sw2_quick_group);
    sw2_disable_pc_pointer_check->setToolTip(
        tr("Completely turns off OS mouse and laptop trackpad pointer/touch forwarding into "
           "games while keeping Joy-Con 2 optical mouse and Pro Controller 2 gyro active."));
    sw2_mouse_sens_slider = new QSlider(Qt::Horizontal, sw2_quick_group);
    sw2_mouse_sens_slider->setRange(1, 1000);
    sw2_mouse_sens_slider->setMinimumWidth(140);
    sw2_mouse_sens_label = new QLabel(QStringLiteral("1.00x"), sw2_quick_group);
    sw2_mouse_sens_label->setMinimumWidth(42);
    row2b->addWidget(sw2_disable_pc_pointer_check);
    row2b->addSpacing(10);
    row2b->addWidget(new QLabel(tr("Mouse Sensitivity:"), sw2_quick_group));
    row2b->addWidget(sw2_mouse_sens_slider, 1);
    row2b->addWidget(sw2_mouse_sens_label);
    outer->addLayout(row2b);

    auto* row3 = new QHBoxLayout;
    row3->setSpacing(10);
    const QString big_lbl_css = QStringLiteral("font-size: 11pt; font-weight: 700;");
    const QString big_combo_css =
        QStringLiteral("QComboBox { min-height: 32px; font-size: 10.5pt; padding: 4px 10px; }");
    auto* gl_lbl = new QLabel(tr("GL:"), sw2_quick_group);
    auto* gr_lbl = new QLabel(tr("GR:"), sw2_quick_group);
    auto* c_lbl = new QLabel(tr("C:"), sw2_quick_group);
    gl_lbl->setStyleSheet(big_lbl_css);
    gr_lbl->setStyleSheet(big_lbl_css);
    c_lbl->setStyleSheet(big_lbl_css);
    sw2_gl_combo = new QComboBox(sw2_quick_group);
    sw2_gr_combo = new QComboBox(sw2_quick_group);
    sw2_c_combo = new QComboBox(sw2_quick_group);
    sw2_gl_combo->setStyleSheet(big_combo_css);
    sw2_gr_combo->setStyleSheet(big_combo_css);
    sw2_c_combo->setStyleSheet(big_combo_css);
    sw2_gl_combo->setMinimumWidth(155);
    sw2_gr_combo->setMinimumWidth(155);
    sw2_c_combo->setMinimumWidth(155);
    PopulateSwitch2ExtraButtonActions(sw2_gl_combo);
    PopulateSwitch2ExtraButtonActions(sw2_gr_combo);
    PopulateSwitch2ExtraButtonActions(sw2_c_combo);
    row3->addWidget(gl_lbl);
    row3->addWidget(sw2_gl_combo, 1);
    row3->addWidget(gr_lbl);
    row3->addWidget(sw2_gr_combo, 1);
    row3->addWidget(c_lbl);
    row3->addWidget(sw2_c_combo, 1);
    outer->addLayout(row3);

    auto* row_find = new QHBoxLayout;
    row_find->setSpacing(6);
    row_find->addWidget(new QLabel(tr("Find Controllers:"), sw2_quick_group));
    const std::array<QString, 3> tile_labels{
        tr("Pro Controller 2"),
        tr("Joy-Con 2 (L)"),
        tr("Joy-Con 2 (R)"),
    };
    for (std::size_t i = 0; i < sw2_finder_tiles.size(); ++i) {
        auto& tile = sw2_finder_tiles[i];
        tile.btn = new QPushButton(tile_labels[i], sw2_quick_group);
        tile.btn->setEnabled(false);
        tile.ring_btn = new QPushButton(tr("Ring 5s"), sw2_quick_group);
        tile.ring_btn->setEnabled(false);
        tile.ring_btn->setMaximumWidth(72);
        tile.hold_timer = new QTimer(this);
        tile.hold_timer->setSingleShot(true);
        tile.hold_timer->setInterval(250);

        connect(tile.btn, &QPushButton::pressed, this, [this, i] {
            auto& t = sw2_finder_tiles[i];
            if (!t.has_slot) {
                return;
            }
            t.holding = false;
            t.hold_timer->start();
        });
        connect(tile.hold_timer, &QTimer::timeout, this, [this, i] {
            auto& t = sw2_finder_tiles[i];
            if (!t.has_slot) {
                return;
            }
            t.holding = true;
            InputCommon::StartSwitch2FinderHold(t.slot);
            RefreshSwitch2QuickStatus();
        });
        connect(tile.btn, &QPushButton::released, this, [this, i] {
            auto& t = sw2_finder_tiles[i];
            t.hold_timer->stop();
            if (t.holding) {
                t.holding = false;
                InputCommon::StopSwitch2Finder();
            } else if (t.has_slot) {
                InputCommon::StartSwitch2FinderTap(t.slot);
            }
            RefreshSwitch2QuickStatus();
        });
        connect(tile.ring_btn, &QPushButton::clicked, this, [this, i] {
            auto& t = sw2_finder_tiles[i];
            if (!t.has_slot) {
                return;
            }
            if (InputCommon::IsSwitch2FinderActive() &&
                InputCommon::GetSwitch2FinderTargetSlot() == t.slot) {
                InputCommon::StopSwitch2Finder();
            } else {
                InputCommon::StartSwitch2FinderRing(t.slot, 5000u);
            }
            RefreshSwitch2QuickStatus();
        });

        row_find->addWidget(tile.btn);
        row_find->addWidget(tile.ring_btn);
    }
    sw2_find_hint_label = new QLabel(tr("(Click: vibe, Hold: chirp)"), sw2_quick_group);
    row_find->addWidget(sw2_find_hint_label);
    row_find->addStretch(1);
    outer->addLayout(row_find);

    ui->verticalLayout_5->insertWidget(0, sw2_quick_group);

    connect(sw2_scan_toggle_btn, &QPushButton::clicked, this, [this] {
        if (InputCommon::IsSwitch2Scanning()) {
            InputCommon::StopSwitch2ActiveScan();
        } else {
            const int scan_mode = std::clamp(Settings::values.sw2_ble_scan_mode.GetValue(), 0, 2);
            const std::uint32_t duration_ms = (scan_mode == 2) ? 0u : 45000u;
            InputCommon::TriggerSwitch2ActiveScan(duration_ms);
            QTimer::singleShot(1500, this, [this] { UpdateAllInputDevices(); });
            QTimer::singleShot(3500, this, [this] { UpdateAllInputDevices(); });
        }
        RefreshSwitch2QuickStatus();
    });
    connect(sw2_join_split_btn, &QPushButton::clicked, this, [this] {
        const QString msg = ToggleSwitch2JoyConJoinSplit(system.HIDCore());
        sw2_status_label->setText(msg);
        UpdateAllInputDevices();
    });
    connect(sw2_dual_mouse_btn, &QPushButton::clicked, this, [this] {
        ConfigureSwitch2Mouse dialog(this, 0);
        dialog.exec();
    });

    const auto live_apply = [this] { ApplySwitch2QuickControls(); };
    connect(sw2_mouse_enable_check, &QCheckBox::toggled, this, live_apply);
    connect(sw2_disable_pc_pointer_check, &QCheckBox::toggled, this, live_apply);
    connect(sw2_mouse_source_combo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            live_apply);
    connect(sw2_mouse_hand_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, live_apply);
    connect(sw2_mouse_sens_slider, &QSlider::valueChanged, this, [this](int val) {
        sw2_mouse_sens_label->setText(
            QStringLiteral("%1x").arg(static_cast<double>(val) / 100.0, 0, 'f', 2));
        ApplySwitch2QuickControls();
    });
    connect(sw2_gl_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, live_apply);
    connect(sw2_gr_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, live_apply);
    connect(sw2_c_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, live_apply);

    sw2_status_timer = new QTimer(this);
    connect(sw2_status_timer, &QTimer::timeout, this, &ConfigureInput::RefreshSwitch2QuickStatus);
    sw2_status_timer->start(500);
#endif
}

void ConfigureInput::LoadSwitch2QuickControls() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    if (sw2_quick_group == nullptr) {
        return;
    }
    QSignalBlocker b1(sw2_mouse_enable_check);
    QSignalBlocker b1a(sw2_disable_pc_pointer_check);
    QSignalBlocker b1b(sw2_mouse_source_combo);
    QSignalBlocker b2(sw2_mouse_hand_combo);
    QSignalBlocker b3(sw2_mouse_sens_slider);
    QSignalBlocker b4(sw2_gl_combo);
    QSignalBlocker b5(sw2_gr_combo);
    QSignalBlocker b6(sw2_c_combo);

    sw2_mouse_enable_check->setChecked(Settings::values.sw2_mouse_enabled.GetValue());
    sw2_disable_pc_pointer_check->setChecked(
        Settings::values.disable_pc_mouse_trackpad_pointer.GetValue());
    sw2_mouse_source_combo->setCurrentIndex(
        std::clamp(Settings::values.switch2_mouse_source.GetValue(), 0, 3));
    sw2_mouse_hand_combo->setCurrentIndex(
        std::clamp(Settings::values.sw2_mouse_hand_override.GetValue(), 0, 5));
    const int sens = std::clamp(Settings::values.sw2_mouse_sensitivity.GetValue(), 1, 1000);
    sw2_mouse_sens_slider->setValue(sens);
    sw2_mouse_sens_label->setText(
        QStringLiteral("%1x").arg(static_cast<double>(sens) / 100.0, 0, 'f', 2));
    sw2_gl_combo->setCurrentIndex(std::clamp(Settings::values.sw2_btn_gl_action.GetValue(), 0, 23));
    sw2_gr_combo->setCurrentIndex(std::clamp(Settings::values.sw2_btn_gr_action.GetValue(), 0, 23));
    sw2_c_combo->setCurrentIndex(std::clamp(Settings::values.sw2_btn_c_action.GetValue(), 0, 23));
    RefreshSwitch2QuickStatus();
#endif
}

void ConfigureInput::ApplySwitch2QuickControls() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    if (sw2_quick_group == nullptr) {
        return;
    }
    Settings::values.sw2_mouse_enabled.SetValue(sw2_mouse_enable_check->isChecked());
    Settings::values.disable_pc_mouse_trackpad_pointer.SetValue(
        sw2_disable_pc_pointer_check->isChecked());
    const int mouse_src = std::clamp(sw2_mouse_source_combo->currentIndex(), 0, 3);
    Settings::values.switch2_mouse_source.SetValue(mouse_src);
    const int hand_idx = std::clamp(sw2_mouse_hand_combo->currentIndex(), 0, 5);
    Settings::values.sw2_mouse_hand_override.SetValue(hand_idx);
    const int sens = std::clamp(sw2_mouse_sens_slider->value(), 1, 1000);
    Settings::values.sw2_mouse_sensitivity.SetValue(sens);
    auto& mouse_hub = Common::Input::JoyCon2MouseHub::Instance();
    mouse_hub.SetMouseSource(static_cast<Common::Input::MouseSource>(mouse_src));
    mouse_hub.SetHandOverride(static_cast<Common::Input::MouseHandOverride>(hand_idx));
    mouse_hub.SetSensitivityPercent(sens);
    mouse_hub.SetSensorEnabled(sw2_mouse_enable_check->isChecked() &&
                               hand_idx != static_cast<int>(Common::Input::MouseHandOverride::Off));
    Settings::values.sw2_btn_gl_action.SetValue(std::clamp(sw2_gl_combo->currentIndex(), 0, 23));
    Settings::values.sw2_btn_gr_action.SetValue(std::clamp(sw2_gr_combo->currentIndex(), 0, 23));
    Settings::values.sw2_btn_c_action.SetValue(std::clamp(sw2_c_combo->currentIndex(), 0, 23));
    if (player_controllers[0] != nullptr) {
        player_controllers[0]->ReloadSwitch2ExtraButtons();
    }
    if (advanced != nullptr) {
        advanced->ReloadSwitch2Controls();
    }
    InputCommon::ApplySwitch2LiveSettings();
#endif
}

void ConfigureInput::RefreshSwitch2QuickStatus() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    if (sw2_quick_group == nullptr) {
        return;
    }
    const auto infos = InputCommon::GetSwitch2DeviceInfos();
    if (infos.empty()) {
        sw2_status_label->setText(tr("No Switch 2 controllers connected"));
    } else {
        QStringList parts;
        for (const auto& d : infos) {
            const QString tr_str = (d.transport == SW2_TRANSPORT_USB)              ? tr("USB")
                                   : (d.transport == SW2_TRANSPORT_BLE_WINUSB_HCI) ? tr("HCI")
                                                                                   : tr("BLE");
            parts << QStringLiteral("%1 (%2 %3Hz %4ms %5%)")
                         .arg(QString::fromStdString(d.name))
                         .arg(tr_str)
                         .arg(d.polling_hz, 0, 'f', 0)
                         .arg(d.ci_ms, 0, 'f', 1)
                         .arg(d.battery_percent);
        }
        sw2_status_label->setText(parts.join(QStringLiteral(" | ")));
    }
    const bool scanning = InputCommon::IsSwitch2Scanning();
    const std::uint32_t remaining_ms = InputCommon::GetSwitch2ScanRemainingMs();
    const std::uint32_t remaining_s = (remaining_ms + 999u) / 1000u;
    if (scanning) {
        sw2_saw_active_scan = true;
        sw2_scan_timed_out_empty = false;
    } else if (sw2_saw_active_scan) {
        sw2_saw_active_scan = false;
        sw2_scan_timed_out_empty = infos.empty();
    }
    if (!infos.empty()) {
        sw2_scan_timed_out_empty = false;
    }

    if (scanning && remaining_s > 0u) {
        sw2_scanner_badge->setText(tr("Scanner: Active (%1s)").arg(remaining_s));
    } else {
        sw2_scanner_badge->setText(scanning ? tr("Scanner: Active")
                                            : tr("Scanner: Idle (Radio Free)"));
    }
    sw2_scan_toggle_btn->setText(scanning ? tr("Stop Scanning") : tr("Start Scanning"));

    std::array<bool, 3> found_slot{false, false, false};
    std::array<std::uint32_t, 3> matched_slot{0, 0, 0};
    for (const auto& d : infos) {
        if ((d.kind == SW2_KIND_PRO_CONTROLLER2 || d.kind == SW2_KIND_THIRD_PARTY_SW2) &&
            !found_slot[0]) {
            found_slot[0] = true;
            matched_slot[0] = d.slot;
        } else if (d.kind == SW2_KIND_JOYCON2_LEFT && !found_slot[1]) {
            found_slot[1] = true;
            matched_slot[1] = d.slot;
        } else if (d.kind == SW2_KIND_JOYCON2_RIGHT && !found_slot[2]) {
            found_slot[2] = true;
            matched_slot[2] = d.slot;
        }
    }
    const bool finder_active = InputCommon::IsSwitch2FinderActive();
    const std::uint32_t finder_slot = InputCommon::GetSwitch2FinderTargetSlot();
    const QString offline_css = QStringLiteral("color: rgba(128, 128, 128, 140);");
    const QString active_css = QStringLiteral("font-weight: 600;");
    for (std::size_t i = 0; i < sw2_finder_tiles.size(); ++i) {
        auto& tile = sw2_finder_tiles[i];
        if (tile.btn == nullptr || tile.ring_btn == nullptr) {
            continue;
        }
        tile.has_slot = found_slot[i];
        tile.slot = matched_slot[i];
        if (!tile.has_slot) {
            if (tile.holding) {
                tile.holding = false;
                if (tile.hold_timer != nullptr) {
                    tile.hold_timer->stop();
                }
            }
            tile.btn->setEnabled(false);
            tile.ring_btn->setEnabled(false);
            tile.btn->setStyleSheet(offline_css);
            tile.ring_btn->setStyleSheet(offline_css);
            tile.ring_btn->setText(tr("Ring 5s"));
            const QString tip =
                tr("Offline — connect this Switch 2 controller to locate it with HD Rumble 2. "
                   "HD Rumble 2 acoustic finding does not apply to Switch 1 or non-Switch 2 "
                   "controllers.");
            tile.btn->setToolTip(tip);
            tile.ring_btn->setToolTip(tip);
        } else {
            const bool is_target = finder_active && finder_slot == tile.slot;
            tile.btn->setEnabled(true);
            tile.ring_btn->setEnabled(true);
            tile.btn->setStyleSheet(is_target ? active_css : QString{});
            tile.ring_btn->setStyleSheet(is_target ? active_css : QString{});
            tile.ring_btn->setText(is_target ? tr("Stop") : tr("Ring 5s"));
            const QString tip =
                tr("Click briefly for a tactile rumble pulse, or press and hold (>250 ms) "
                   "for a continuous audible HD Rumble 2 locating chirp.");
            tile.btn->setToolTip(tip);
            tile.ring_btn->setToolTip(
                is_target ? tr("Stop locating chirp")
                          : tr("Play a 5-second hands-free audible locating chirp"));
        }
    }

    if (sw2_help_panel != nullptr && sw2_help_panel->isVisible()) {
        const bool adapter_ok = InputCommon::IsSwitch2AdapterAvailable();
        const bool stale_pair = InputCommon::HasSwitch2StaleOsPairing();
        bool has_l = false;
        bool has_r = false;
        bool has_pro = false;
        for (const auto& d : infos) {
            if (d.kind == SW2_KIND_JOYCON2_LEFT) {
                has_l = true;
            } else if (d.kind == SW2_KIND_JOYCON2_RIGHT) {
                has_r = true;
            } else {
                has_pro = true;
            }
        }
        const bool any_connected = !infos.empty();
        const QString green_css = QStringLiteral("color: #2e8b57; font-weight: 600;");
        const QString warn_css = QStringLiteral("color: #c87a19; font-weight: 600;");

        if (adapter_ok && !stale_pair) {
            sw2_help_step1_label->setText(
                tr("✓ 1. OS Bluetooth is ON — do NOT pair in OS Bluetooth Settings (Windows "
                   "Settings hijacks bondless BLE until removed there)."));
            sw2_help_step1_label->setStyleSheet(green_css);
        } else {
            sw2_help_step1_label->setText(
                tr("! 1. Turn ON OS Bluetooth and remove any Switch 2 entry from OS Bluetooth "
                   "Settings so bondless BLE can connect."));
            sw2_help_step1_label->setStyleSheet(warn_css);
        }

        sw2_help_scan_btn->setText(scanning ? tr("Stop Scan") : tr("Start Scan"));
        if (scanning) {
            const QString countdown =
                remaining_s > 0u ? tr(" (%1s left)").arg(remaining_s) : QString{};
            sw2_help_step2_label->setText(
                tr("✓ 2. Scanning for Switch 2 controllers%1 — ready for SYNC!").arg(countdown));
            sw2_help_step2_label->setStyleSheet(green_css);
        } else if (any_connected) {
            sw2_help_step2_label->setText(
                tr("✓ 2. Controller connected — click Start Scan anytime to add more pads."));
            sw2_help_step2_label->setStyleSheet(green_css);
        } else {
            sw2_help_step2_label->setText(
                tr("2. Click \"Start Scan\" (or \"Scan / Add Controller\") to open a 30 s window."));
            sw2_help_step2_label->setStyleSheet(QString{});
        }

        if (any_connected) {
            sw2_help_step3_label->setText(
                tr("✓ 3. Controller paired! Hold SYNC on another pad to add more."));
            sw2_help_step3_label->setStyleSheet(green_css);
        } else {
            sw2_help_step3_label->setText(
                tr("3. Hold the small circular SYNC button on the side rail of Joy-Con 2 (L) and "
                   "Joy-Con 2 (R) — or the top edge of Pro Controller 2 — until LEDs flash back "
                   "and forth."));
            sw2_help_step3_label->setStyleSheet(QString{});
        }

        sw2_help_jc_l_label->setText(has_l ? tr("✓ Joy-Con 2 (L) connected")
                                           : tr("○ Joy-Con 2 (L) waiting..."));
        sw2_help_jc_l_label->setStyleSheet(has_l ? green_css : QString{});

        if (has_r && has_l) {
            sw2_help_jc_r_label->setText(tr("✓ Joy-Con 2 (R) connected (Auto-paired as Dual)"));
            sw2_help_jc_r_label->setStyleSheet(green_css);
        } else if (has_r) {
            sw2_help_jc_r_label->setText(tr("✓ Joy-Con 2 (R) connected"));
            sw2_help_jc_r_label->setStyleSheet(green_css);
        } else {
            sw2_help_jc_r_label->setText(tr("○ Joy-Con 2 (R) waiting..."));
            sw2_help_jc_r_label->setStyleSheet(QString{});
        }

        sw2_help_pro_label->setVisible(has_pro);
        if (has_pro) {
            sw2_help_pro_label->setText(tr("✓ Pro Controller 2 connected"));
            sw2_help_pro_label->setStyleSheet(green_css);
        }

        if (!scanning && any_connected) {
            sw2_help_radio_label->setText(tr("✓ Scanner stopped automatically (Radio Free)"));
            sw2_help_radio_label->setStyleSheet(green_css);
        } else if (scanning && remaining_s > 0u) {
            sw2_help_radio_label->setText(tr("○ Scanning... %1s left").arg(remaining_s));
            sw2_help_radio_label->setStyleSheet(QString{});
        } else if (scanning) {
            sw2_help_radio_label->setText(tr("○ Scanner active"));
            sw2_help_radio_label->setStyleSheet(QString{});
        } else {
            sw2_help_radio_label->setText(tr("○ Scanner idle"));
            sw2_help_radio_label->setStyleSheet(QString{});
        }

        if (!adapter_ok) {
            sw2_help_troubleshoot_label->setText(
                tr("Troubleshooting: Bluetooth appears turned off or unavailable — enable "
                   "Bluetooth in OS Settings and click Start Scan."));
            sw2_help_troubleshoot_label->setStyleSheet(warn_css);
            sw2_help_troubleshoot_label->setVisible(true);
        } else if (stale_pair) {
            sw2_help_troubleshoot_label->setText(
                tr("Troubleshooting: A Switch 2 controller is paired in OS Bluetooth Settings — "
                   "remove it there so bondless BLE can connect cleanly."));
            sw2_help_troubleshoot_label->setStyleSheet(warn_css);
            sw2_help_troubleshoot_label->setVisible(true);
        } else if (sw2_scan_timed_out_empty) {
            sw2_help_troubleshoot_label->setText(
                tr("Troubleshooting: No controller found before scan ended — wait ~10 s for the "
                   "controller's pairing cooldown, then click Start Scan and hold SYNC."));
            sw2_help_troubleshoot_label->setStyleSheet(warn_css);
            sw2_help_troubleshoot_label->setVisible(true);
        } else {
            sw2_help_troubleshoot_label->setVisible(false);
        }
    }
#endif
}

void ConfigureInput::PropagatePlayerNumberChanged(size_t player_index, bool checked,
                                                  bool reconnect_current) {
    connected_controller_checkboxes[player_index]->setChecked(checked);

    if (checked) {
        if (player_index > 0) {
            PropagatePlayerNumberChanged(player_index - 1, checked);
        }
    } else {
        if (player_index < connected_controller_checkboxes.size() - 1) {
            PropagatePlayerNumberChanged(player_index + 1, checked);
        }
    }

    if (reconnect_current) {
        connected_controller_checkboxes[player_index]->setCheckState(Qt::Checked);
    }
}

QList<QWidget*> ConfigureInput::GetSubTabs() const {
    return {
        ui->tabPlayer1, ui->tabPlayer2, ui->tabPlayer3, ui->tabPlayer4,  ui->tabPlayer5,
        ui->tabPlayer6, ui->tabPlayer7, ui->tabPlayer8, ui->tabAdvanced,
    };
}

void ConfigureInput::ApplyConfiguration() {
    const bool was_global = Settings::values.players.UsingGlobal();
    Settings::values.players.SetGlobal(true);
    for (auto* controller : player_controllers) {
        controller->ApplyConfiguration();
    }

    advanced->ApplyConfiguration();

    const bool pre_docked_mode = Settings::IsDockedMode();
    const bool docked_mode_selected = ui->radioDocked->isChecked();
    Settings::values.use_docked_mode.SetValue(
        docked_mode_selected ? Settings::ConsoleMode::Docked : Settings::ConsoleMode::Handheld);
    OnDockedModeChanged(pre_docked_mode, docked_mode_selected, system);

    Settings::values.vibration_enabled.SetValue(ui->vibrationGroup->isChecked());
    Settings::values.motion_enabled.SetValue(ui->motionGroup->isChecked());
    ApplySwitch2QuickControls();
    Settings::values.players.SetGlobal(was_global);
}

void ConfigureInput::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        RetranslateUI();
    }

    QWidget::changeEvent(event);
}

void ConfigureInput::RetranslateUI() {
    ui->retranslateUi(this);
}

void ConfigureInput::LoadConfiguration() {
    const auto* handheld = system.HIDCore().GetEmulatedController(Core::HID::NpadIdType::Handheld);

    LoadPlayerControllerIndices();
    UpdateDockedState(handheld->IsConnected());

    ui->vibrationGroup->setChecked(Settings::values.vibration_enabled.GetValue());
    ui->motionGroup->setChecked(Settings::values.motion_enabled.GetValue());
    LoadSwitch2QuickControls();
}

void ConfigureInput::LoadPlayerControllerIndices() {
    for (std::size_t i = 0; i < connected_controller_checkboxes.size(); ++i) {
        if (i == 0) {
            auto* handheld =
                system.HIDCore().GetEmulatedController(Core::HID::NpadIdType::Handheld);
            if (handheld->IsConnected()) {
                connected_controller_checkboxes[i]->setChecked(true);
                continue;
            }
        }
        const auto* controller = system.HIDCore().GetEmulatedControllerByIndex(i);
        connected_controller_checkboxes[i]->setChecked(controller->IsConnected());
    }
}

void ConfigureInput::ClearAll() {
    auto* player_tab = static_cast<ConfigureInputPlayer*>(ui->consoleInputSettings->parent());
    player_tab->ClearAll();
}

void ConfigureInput::RestoreDefaults() {
    auto* player_tab = static_cast<ConfigureInputPlayer*>(ui->consoleInputSettings->parent());
    player_tab->RestoreDefaults();

    ui->radioDocked->setChecked(true);
    ui->radioUndocked->setChecked(false);
    ui->vibrationGroup->setChecked(true);
    ui->motionGroup->setChecked(true);
    if (sw2_quick_group != nullptr) {
        sw2_mouse_enable_check->setChecked(true);
        sw2_disable_pc_pointer_check->setChecked(false);
        sw2_mouse_source_combo->setCurrentIndex(0);
        sw2_mouse_hand_combo->setCurrentIndex(0);
        sw2_mouse_sens_slider->setValue(100);
        sw2_gl_combo->setCurrentIndex(0);
        sw2_gr_combo->setCurrentIndex(0);
        sw2_c_combo->setCurrentIndex(0);
        ApplySwitch2QuickControls();
    }
}

void ConfigureInput::UpdateDockedState(bool is_handheld) {
    ui->radioDocked->setEnabled(!is_handheld);
    ui->radioUndocked->setEnabled(!is_handheld);

    ui->radioDocked->setChecked(Settings::IsDockedMode());
    ui->radioUndocked->setChecked(!Settings::IsDockedMode());

    if (is_handheld) {
        ui->radioUndocked->setChecked(true);
    }
}

void ConfigureInput::UpdateAllInputDevices() {
    for (const auto& player : player_controllers) {
        player->UpdateInputDeviceCombobox();
    }
}

void ConfigureInput::UpdateAllInputProfiles(std::size_t player_index) {
    for (std::size_t i = 0; i < player_controllers.size(); ++i) {
        if (i == player_index) {
            continue;
        }

        player_controllers[i]->UpdateInputProfiles();
    }
}
