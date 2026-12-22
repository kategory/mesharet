// Copyright (C) 2026 Jörg Kunze
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Mesharet.
//
// Mesharet is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Mesharet is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with Mesharet.  If not, see <https://www.gnu.org/licenses/>.

import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import St from 'gi://St';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as ModalDialog from 'resource:///org/gnome/shell/ui/modalDialog.js';
import * as PanelMenu from 'resource:///org/gnome/shell/ui/panelMenu.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';

const DAEMON_BUS_NAME = 'de.kategory.Mesharet';
const DAEMON_OBJECT_PATH = '/de/kategory/Mesharet';
const SHELL_BRIDGE_OBJECT_PATH = '/de/kategory/Mesharet/ShellBridge';

const DAEMON_IFACE_XML = `
<node>
    <interface name="de.kategory.Mesharet">
        <method name="ToggleListening"/>
        <method name="InvokeAction">
            <arg type="s" direction="in" name="actionId"/>
        </method>
        <method name="InvokeActionWithPayload">
            <arg type="s" direction="in" name="actionId"/>
            <arg type="s" direction="in" name="payload"/>
        </method>
        <method name="GetUiSnapshot">
            <arg type="s" direction="out" name="snapshotJson"/>
        </method>
        <method name="GetAboutInfo">
            <arg type="s" direction="out" name="aboutJson"/>
        </method>
        <method name="GetConfig">
            <arg type="s" direction="out" name="mistralApiKey"/>
            <arg type="s" direction="out" name="configPath"/>
            <arg type="b" direction="out" name="envOverrideActive"/>
        </method>
        <method name="SetMistralApiKey">
            <arg type="s" direction="in" name="apiKey"/>
            <arg type="b" direction="out" name="ok"/>
            <arg type="s" direction="out" name="errorMessage"/>
        </method>
        <method name="DeferApiKeyPrompt">
            <arg type="b" direction="out" name="ok"/>
            <arg type="s" direction="out" name="errorMessage"/>
        </method>
        <method name="RegisterShellBridge">
            <arg type="s" direction="in" name="busName"/>
        </method>
        <method name="NotifyFocusChanged">
            <arg type="u" direction="in" name="windowId"/>
            <arg type="s" direction="in" name="wmClass"/>
        </method>
        <method name="NotifyHudPointerState">
            <arg type="b" direction="in" name="pointerOverHud"/>
        </method>
        <signal name="UiSnapshotChanged">
            <arg type="s" name="snapshotJson"/>
        </signal>
        <signal name="NotificationRequested">
            <arg type="s" name="title"/>
            <arg type="s" name="body"/>
            <arg type="b" name="isError"/>
        </signal>
        <signal name="ConfigPromptRequested">
            <arg type="s" name="reason"/>
        </signal>
        <signal name="AboutRequested"/>
        <signal name="TextDialogRequested">
            <arg type="s" name="dialogJson"/>
        </signal>
    </interface>
</node>`;

const SHELL_BRIDGE_IFACE_XML = `
<node>
    <interface name="de.kategory.Mesharet.ShellBridge">
        <method name="GetClipboardText">
            <arg type="b" direction="out" name="hasText"/>
            <arg type="s" direction="out" name="text"/>
        </method>
        <method name="SetClipboardText">
            <arg type="s" direction="in" name="text"/>
            <arg type="b" direction="out" name="ok"/>
        </method>
        <method name="GetFocusedWindow">
            <arg type="u" direction="out" name="windowId"/>
            <arg type="s" direction="out" name="wmClass"/>
            <arg type="b" direction="out" name="pointerOverHud"/>
        </method>
    </interface>
</node>`;

const DaemonProxy = Gio.DBusProxy.makeProxyWrapper(DAEMON_IFACE_XML);

export default class MesharetExtension extends Extension {
    enable() {
        this._settings = this.getSettings();
        this._daemonConnected = false;
        this._daemonProxy = null;
        this._uiSnapshotSigId = 0;
        this._notificationSigId = 0;
        this._configPromptSigId = 0;
        this._aboutRequestedSigId = 0;
        this._textDialogRequestedSigId = 0;
        this._focusSignalId = 0;
        this._stageCaptureId = 0;

        this._uiSnapshot = null;
        this._aboutInfo = null;
        this._trayMenuOpen = false;
        this._lastTrayMenuJson = '';
        this._lastHudPillsJson = '';

        this._pointerOverHud = false;
        this._draggingHud = false;
        this._dragStartX = 0;
        this._dragStartY = 0;
        this._dragOriginX = 0;
        this._dragOriginY = 0;
        this._customHudPos = null;
        this._aboutDialog = null;
        this._configDialog = null;
        this._textEditDialog = null;

        this._createPanelIndicator();
        this._createMiniHud();
        this._exportShellBridge();

        this._focusSignalId = global.display.connect('notify::focus-window', () => {
            this._onFocusWindowChanged();
        });

        Main.wm.addKeybinding(
            'toggle-listening',
            this._settings,
            Meta.KeyBindingFlags.IGNORE_AUTOREPEAT,
            Shell.ActionMode.NORMAL | Shell.ActionMode.OVERVIEW,
            () => {
                if (this._daemonConnected) {
                    this._callDaemon('ToggleListening');
                } else {
                    Main.notify('mesharet', 'mesharet daemon is not running. Start mesharet first.');
                }
            }
        );

        this._nameWatchId = Gio.bus_watch_name(
            Gio.BusType.SESSION,
            DAEMON_BUS_NAME,
            Gio.BusNameWatcherFlags.NONE,
            () => this._onDaemonAppeared(),
            () => this._onDaemonVanished()
        );
    }

    disable() {
        Main.wm.removeKeybinding('toggle-listening');

        if (this._nameWatchId) {
            Gio.bus_unwatch_name(this._nameWatchId);
            this._nameWatchId = 0;
        }

        if (this._focusSignalId) {
            global.display.disconnect(this._focusSignalId);
            this._focusSignalId = 0;
        }

        this._stopHudDrag();
        this._closeConfigDialog();
        this._closeTextEditDialog();
        this._closeAboutDialog();
        this._disconnectDaemonProxy();

        if (this._shellBridgeExported) {
            this._shellBridgeExported.unexport();
            this._shellBridgeExported = null;
        }

        if (this._hudTooltip) {
            Main.layoutManager.uiGroup.remove_child(this._hudTooltip);
            this._hudTooltip.destroy();
            this._hudTooltip = null;
        }

        if (this._hud) {
            Main.layoutManager.uiGroup.remove_child(this._hud);
            this._hud.destroy();
            this._hud = null;
        }

        if (this._indicator) {
            this._indicator.destroy();
            this._indicator = null;
        }

        this._settings = null;
    }

    _createPanelIndicator() {
        this._indicator = new PanelMenu.Button(0.0, 'mesharet', false);

        const panelBox = new St.BoxLayout({
            style_class: 'mesharet-panel-box',
            y_align: Clutter.ActorAlign.CENTER,
        });

        const iconPath = `${this.path}/icons/kategory.svg`;
        const iconFile = Gio.File.new_for_path(iconPath);
        const gicon = iconFile.query_exists(null)
            ? Gio.icon_new_for_string(iconPath)
            : Gio.ThemedIcon.new('audio-input-microphone-symbolic');

        this._panelIcon = new St.Icon({
            gicon,
            style_class: 'system-status-icon mesharet-panel-icon',
        });
        this._panelDot = new St.Widget({
            style_class: 'mesharet-panel-dot mesharet-panel-dot-offline',
            y_align: Clutter.ActorAlign.CENTER,
        });

        panelBox.add_child(this._panelIcon);
        panelBox.add_child(this._panelDot);
        this._indicator.add_child(panelBox);

        this._indicator.menu.connect('open-state-changed', (_menu, isOpen) => {
            this._trayMenuOpen = isOpen;
            if (isOpen && this._daemonConnected && this._daemonProxy) {
                this._daemonProxy.GetUiSnapshotRemote((result, err) => {
                    if (!err && result && result[0]) {
                        this._applyUiSnapshotJson(result[0]);
                    }
                });
            }
        });

        Main.panel.addToStatusArea('mesharet-indicator', this._indicator, 1, 'right');
        this._rebuildTrayMenu();
        this._updateIndicatorUi();
    }

    _rebuildTrayMenu() {
        if (!this._indicator) {
            return;
        }

        const menuItems =
            this._daemonConnected && this._uiSnapshot?.trayMenu?.items
                ? this._uiSnapshot.trayMenu.items
                : null;
        const serialized = menuItems ? JSON.stringify(menuItems) : 'offline';
        if (serialized === this._lastTrayMenuJson) {
            return;
        }
        this._lastTrayMenuJson = serialized;

        this._indicator.menu.removeAll();

        if (!menuItems) {
            const statusItem = new PopupMenu.PopupMenuItem('mesharet daemon not running', {
                reactive: false,
            });
            this._indicator.menu.addMenuItem(statusItem);
            return;
        }

        for (const item of menuItems) {
            if (item.kind === 'separator') {
                this._indicator.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
                continue;
            }

            if (item.kind === 'toggle') {
                const switchItem = new PopupMenu.PopupSwitchMenuItem(
                    item.label ?? '',
                    Boolean(item.checked)
                );
                switchItem.sensitive = item.enabled !== false;
                switchItem.connect('toggled', () => {
                    if (item.actionId) {
                        this._callDaemon('InvokeAction', item.actionId);
                    }
                });
                this._indicator.menu.addMenuItem(switchItem);
                continue;
            }

            const menuItem = new PopupMenu.PopupMenuItem(item.label ?? '');
            menuItem.sensitive = item.enabled !== false;
            if (item.kind === 'radio') {
                menuItem.setOrnament(
                    item.checked ? PopupMenu.Ornament.DOT : PopupMenu.Ornament.NONE
                );
            }
            menuItem.connect('activate', () => {
                if (item.actionId) {
                    this._callDaemon('InvokeAction', item.actionId);
                }
            });
            this._indicator.menu.addMenuItem(menuItem);
        }
    }

    _createMiniHud() {
        this._hud = new St.BoxLayout({
            style_class: 'mesharet-hud',
            vertical: true,
            reactive: true,
            can_focus: false,
            track_hover: true,
            visible: false,
        });

        this._hud.connect('notify::hover', () => {
            this._pointerOverHud = this._hud.hover;
            if (this._daemonConnected) {
                this._callDaemon('NotifyHudPointerState', this._pointerOverHud);
            }
        });

        this._hud.connect('button-press-event', (_actor, event) => {
            if (event.get_button() !== Clutter.BUTTON_PRIMARY) {
                return Clutter.EVENT_PROPAGATE;
            }
            const [stageX, stageY] = event.get_coords();
            this._startHudDrag(stageX, stageY);
            return Clutter.EVENT_STOP;
        });

        const topRow = new St.BoxLayout({
            style_class: 'mesharet-hud-top-row',
            x_expand: true,
            y_align: Clutter.ActorAlign.CENTER,
        });

        this._hudDot = new St.Widget({
            style_class: 'mesharet-hud-dot mesharet-dot-tone-positive',
            y_align: Clutter.ActorAlign.CENTER,
        });

        this._hudTitle = new St.Label({
            text: 'mesharet',
            style_class: 'mesharet-hud-title',
            x_expand: true,
            y_align: Clutter.ActorAlign.CENTER,
        });

        this._hudPillsBox = new St.BoxLayout({
            style_class: 'mesharet-hud-pills',
            y_align: Clutter.ActorAlign.CENTER,
        });

        this._hudTooltip = new St.Label({
            text: '',
            style_class: 'mesharet-hud-tooltip',
            visible: false,
            reactive: false,
            can_focus: false,
        });
        Main.layoutManager.uiGroup.add_child(this._hudTooltip);

        topRow.add_child(this._hudDot);
        topRow.add_child(this._hudTitle);
        topRow.add_child(this._hudPillsBox);

        this._hudStatus = new St.Label({
            text: '',
            style_class: 'mesharet-hud-status',
        });

        this._hud.add_child(topRow);
        this._hud.add_child(this._hudStatus);

        Main.layoutManager.uiGroup.add_child(this._hud);
    }

    _attachHudTooltip(actor, tooltipText) {
        if (!tooltipText) {
            return;
        }
        actor.connect('notify::hover', () => {
            if (!this._hudTooltip) {
                return;
            }
            if (actor.hover && this._hud?.visible) {
                this._hudTooltip.text = tooltipText;
                const [actorX, actorY] = actor.get_transformed_position();
                const [actorW] = actor.get_transformed_size();
                const [, tipW] = this._hudTooltip.get_preferred_width(-1);
                const [, tipH] = this._hudTooltip.get_preferred_height(tipW);
                const tipX = Math.round(actorX + (actorW - tipW) / 2);
                const tipY = Math.round(Math.max(4, actorY - tipH - 6));
                this._hudTooltip.set_position(tipX, tipY);
                this._hudTooltip.visible = true;
            } else {
                this._hudTooltip.visible = false;
            }
        });
    }

    _rebuildHudPills(pills) {
        if (!this._hudPillsBox) {
            return;
        }

        const pillList = Array.isArray(pills) ? pills : [];
        const serialized = JSON.stringify(pillList);
        if (serialized === this._lastHudPillsJson) {
            return;
        }
        this._lastHudPillsJson = serialized;

        if (this._hudTooltip) {
            this._hudTooltip.visible = false;
        }
        this._hudPillsBox.destroy_all_children();

        for (let index = 0; index < pillList.length; ++index) {
            const pill = pillList[index];
            const clickable = Boolean(pill.actionId);
            const classes = [
                'mesharet-pill',
                `mesharet-pill-tone-${pill.tone ?? 'neutral'}`,
                `mesharet-pill-size-${pill.sizeHint ?? 'standard'}`,
            ];
            if (clickable) {
                classes.push('mesharet-pill-clickable');
            }
            if (pill.groupedWithNext) {
                classes.push('mesharet-pill-grouped');
            }
            if (index === pillList.length - 1) {
                classes.push('mesharet-pill-last');
            }

            const actor = new St.Label({
                text: pill.label ?? '',
                style_class: classes.join(' '),
                reactive: clickable,
                can_focus: false,
                track_hover: clickable || Boolean(pill.tooltip),
                y_align: Clutter.ActorAlign.CENTER,
            });
            if (clickable) {
                actor.connect('button-press-event', () => Clutter.EVENT_STOP);
                actor.connect('button-release-event', () => {
                    this._callDaemon('InvokeAction', pill.actionId);
                    return Clutter.EVENT_STOP;
                });
            }
            this._attachHudTooltip(actor, pill.tooltip ?? '');
            this._hudPillsBox.add_child(actor);
        }

        this._hudPillsBox.visible = pillList.length > 0;
    }

    _closeConfigDialog() {
        if (this._configDialog) {
            this._configDialog.close();
            this._configDialog.destroy();
            this._configDialog = null;
        }
    }

    _openConfigDialog(promptMode = 'manual') {
        if (!this._daemonProxy || !this._daemonConnected) {
            if (promptMode === 'manual') {
                Main.notify('mesharet', 'mesharet daemon is not running. Start mesharet first.');
            }
            return;
        }
        if (this._configDialog) {
            return;
        }

        this._daemonProxy.GetConfigRemote((result, err) => {
            if (err || !result) {
                Main.notify('mesharet', 'Failed to read configuration from mesharet daemon.');
                return;
            }
            const [mistralApiKey, configPath, envOverrideActive] = result;
            this._showConfigDialog(
                mistralApiKey ?? '',
                configPath ?? '',
                Boolean(envOverrideActive),
                promptMode
            );
        });
    }

    _showConfigDialog(initialApiKey, configPath, envOverrideActive, promptMode = 'manual') {
        this._closeConfigDialog();

        const dialog = new ModalDialog.ModalDialog({
            styleClass: 'mesharet-config-dialog',
            destroyOnClose: true,
        });

        const contentBox = new St.BoxLayout({
            vertical: true,
            style_class: 'mesharet-config-content',
        });

        const titleText =
            promptMode === 'startup'
                ? 'Mesharet Setup'
                : promptMode === 'usageAttempt'
                  ? 'Mesharet - API Key Required'
                  : 'Mesharet Configuration';
        const titleLabel = new St.Label({
            text: titleText,
            style_class: 'mesharet-about-title',
        });

        contentBox.add_child(titleLabel);

        if (promptMode === 'startup' || promptMode === 'usageAttempt') {
            const promptText =
                promptMode === 'startup'
                    ? 'Welcome to Mesharet! Enter your Mistral API key to enable voice dictation, ' +
                      'or choose Later to configure it when you are ready.'
                    : 'A Mistral API key is required before starting dictation. Enter your key ' +
                      'below to continue.';
            const promptLabel = new St.Label({
                text: promptText,
                style_class: 'mesharet-config-info',
            });
            promptLabel.clutter_text.line_wrap = true;
            contentBox.add_child(promptLabel);
        }

        const keyLabel = new St.Label({
            text: 'Mistral API Key:',
            style_class: 'mesharet-config-label',
        });

        const keyEntry = new St.PasswordEntry({
            text: initialApiKey,
            hint_text: 'Enter Mistral API key',
            style_class: 'mesharet-config-entry',
            can_focus: true,
            x_expand: true,
        });

        const pathLabel = new St.Label({
            text: configPath ? `Config file: ${configPath}` : '',
            style_class: 'mesharet-config-info',
        });
        pathLabel.clutter_text.line_wrap = true;

        const errorLabel = new St.Label({
            text: '',
            style_class: 'mesharet-config-error',
            visible: false,
        });
        errorLabel.clutter_text.line_wrap = true;

        contentBox.add_child(keyLabel);
        contentBox.add_child(keyEntry);
        if (configPath) {
            contentBox.add_child(pathLabel);
        }
        if (envOverrideActive) {
            const envNote = new St.Label({
                text:
                    'Note: MISTRAL_API_KEY environment variable is currently set and overrides ' +
                    'the saved key.',
                style_class: 'mesharet-config-note',
            });
            envNote.clutter_text.line_wrap = true;
            contentBox.add_child(envNote);
        }
        contentBox.add_child(errorLabel);

        const saveAction = () => {
            if (!this._daemonProxy || !this._daemonConnected) {
                errorLabel.text = 'mesharet daemon is not connected.';
                errorLabel.visible = true;
                return;
            }
            const nextKey = keyEntry.get_text() ?? '';
            this._daemonProxy.SetMistralApiKeyRemote(nextKey, (result, err) => {
                if (err || !result) {
                    errorLabel.text = 'Failed to save configuration.';
                    errorLabel.visible = true;
                    return;
                }
                const [ok, errorMessage] = result;
                if (!ok) {
                    errorLabel.text = errorMessage || 'Failed to save configuration.';
                    errorLabel.visible = true;
                    return;
                }
                dialog.close();
                if (promptMode === 'usageAttempt' && nextKey.trim().length > 0) {
                    this._callDaemon('ToggleListening');
                }
            });
        };

        const secondaryAction = () => {
            if (promptMode === 'startup' && this._daemonProxy && this._daemonConnected) {
                this._daemonProxy.DeferApiKeyPromptRemote(() => {});
            }
            dialog.close();
        };

        keyEntry.clutter_text.connect('activate', saveAction);

        dialog.contentLayout.add_child(contentBox);
        dialog.addButton({
            label: promptMode === 'startup' ? 'Later' : 'Cancel',
            action: secondaryAction,
            key: Clutter.KEY_Escape,
        });
        dialog.addButton({
            label: 'Save',
            action: saveAction,
            default: true,
        });

        dialog.connect('closed', () => {
            if (this._configDialog === dialog) {
                this._configDialog = null;
            }
        });

        this._configDialog = dialog;
        dialog.open();
        dialog.setInitialKeyFocus(keyEntry);
    }

    _closeAboutDialog() {
        if (this._aboutDialog) {
            this._aboutDialog.close();
            this._aboutDialog.destroy();
            this._aboutDialog = null;
        }
    }

    _showAboutDialog() {
        this._closeAboutDialog();

        const dialog = new ModalDialog.ModalDialog({
            styleClass: 'mesharet-about-dialog',
            destroyOnClose: true,
        });

        const contentBox = new St.BoxLayout({
            vertical: true,
            style_class: 'mesharet-about-content',
        });

        const about = this._aboutInfo ?? {
            displayName: 'Mesharet',
            version: '',
            gitCommit: '',
            copyright: '',
            licenseUrl: 'https://www.gnu.org/licenses/',
            body: 'Start the mesharet daemon to view full version and license details.',
        };

        const versionSuffix = about.version
            ? (about.gitCommit ? ` v${about.version} (${about.gitCommit})` : ` v${about.version}`)
            : '';
        const titleLabel = new St.Label({
            text: `${about.displayName}${versionSuffix}`,
            style_class: 'mesharet-about-title',
        });
        const copyrightLabel = new St.Label({
            text: about.copyright ?? '',
            style_class: 'mesharet-about-copyright',
        });
        const licenseLabel = new St.Label({
            text: about.body ?? '',
            style_class: 'mesharet-about-body',
        });
        licenseLabel.clutter_text.line_wrap = true;

        const licenseUrl = about.licenseUrl || 'https://www.gnu.org/licenses/';
        const linkButton = new St.Button({
            label: licenseUrl,
            style_class: 'mesharet-about-link',
            x_align: Clutter.ActorAlign.START,
            can_focus: true,
        });
        linkButton.connect('clicked', () => {
            try {
                Gio.AppInfo.launch_default_for_uri(licenseUrl, null);
            } catch (_err) {
                // Ignore if no default browser is registered in this session.
            }
        });

        contentBox.add_child(titleLabel);
        contentBox.add_child(copyrightLabel);
        contentBox.add_child(licenseLabel);
        contentBox.add_child(linkButton);

        dialog.contentLayout.add_child(contentBox);
        dialog.addButton({
            label: 'Close',
            action: () => dialog.close(),
            key: Clutter.KEY_Escape,
            default: true,
        });

        dialog.connect('closed', () => {
            if (this._aboutDialog === dialog) {
                this._aboutDialog = null;
            }
        });

        this._aboutDialog = dialog;
        dialog.open();
    }

    _closeTextEditDialog() {
        if (this._textEditDialog) {
            this._textEditDialog.close();
            this._textEditDialog.destroy();
            this._textEditDialog = null;
        }
    }

    _showTextEditDialog(dialogSpec) {
        if (!dialogSpec) {
            return;
        }
        this._closeTextEditDialog();

        const dialog = new ModalDialog.ModalDialog({
            styleClass: 'mesharet-text-dialog',
            destroyOnClose: true,
        });

        const contentBox = new St.BoxLayout({
            vertical: true,
            style_class: 'mesharet-text-dialog-content',
        });

        const titleLabel = new St.Label({
            text: dialogSpec.title ?? '',
            style_class: 'mesharet-about-title',
        });
        contentBox.add_child(titleLabel);

        if (dialogSpec.description) {
            const descLabel = new St.Label({
                text: dialogSpec.description,
                style_class: 'mesharet-config-info',
            });
            descLabel.clutter_text.line_wrap = true;
            contentBox.add_child(descLabel);
        }

        const textEntry = new St.Entry({
            text: dialogSpec.text ?? '',
            hint_text: dialogSpec.placeholder ?? '',
            style_class: 'mesharet-text-dialog-entry',
            can_focus: true,
        });
        textEntry.clutter_text.single_line_mode = false;
        textEntry.clutter_text.line_wrap = true;
        contentBox.add_child(textEntry);

        dialog.contentLayout.add_child(contentBox);

        const buttons = Array.isArray(dialogSpec.buttons) ? dialogSpec.buttons : [];
        for (const btn of buttons) {
            const buttonConfig = {
                label: btn.label ?? 'OK',
                action: () => {
                    const editedText = textEntry.get_text() ?? '';
                    dialog.close();
                    if (btn.actionId) {
                        if (btn.submitsText) {
                            this._callDaemon('InvokeActionWithPayload', btn.actionId, editedText);
                        } else {
                            this._callDaemon('InvokeAction', btn.actionId);
                        }
                    }
                },
            };
            if (btn.isDefault) {
                buttonConfig.default = true;
            }
            if (btn.isCancel) {
                buttonConfig.key = Clutter.KEY_Escape;
            }
            dialog.addButton(buttonConfig);
        }

        dialog.connect('closed', () => {
            if (this._textEditDialog === dialog) {
                this._textEditDialog = null;
            }
        });

        this._textEditDialog = dialog;
        dialog.open();
        dialog.setInitialKeyFocus(textEntry);
    }

    _startHudDrag(stageX, stageY) {
        if (!this._hud) {
            return;
        }
        this._draggingHud = true;
        this._dragStartX = stageX;
        this._dragStartY = stageY;
        const [hudX, hudY] = this._hud.get_position();
        this._dragOriginX = hudX;
        this._dragOriginY = hudY;

        if (!this._stageCaptureId) {
            this._stageCaptureId = global.stage.connect('captured-event', (_stage, event) => {
                if (!this._draggingHud || !this._hud) {
                    return Clutter.EVENT_PROPAGATE;
                }
                const type = event.type();
                if (type === Clutter.EventType.MOTION) {
                    const [curX, curY] = event.get_coords();
                    const nextX = Math.round(this._dragOriginX + (curX - this._dragStartX));
                    const nextY = Math.round(this._dragOriginY + (curY - this._dragStartY));
                    this._customHudPos = {x: nextX, y: nextY};
                    this._hud.set_position(nextX, nextY);
                    return Clutter.EVENT_STOP;
                }
                if (type === Clutter.EventType.BUTTON_RELEASE) {
                    this._stopHudDrag();
                    return Clutter.EVENT_STOP;
                }
                return Clutter.EVENT_PROPAGATE;
            });
        }
    }

    _stopHudDrag() {
        this._draggingHud = false;
        if (this._stageCaptureId) {
            global.stage.disconnect(this._stageCaptureId);
            this._stageCaptureId = 0;
        }
    }

    _positionHud() {
        if (!this._hud) {
            return;
        }
        const monitorIndex = Main.layoutManager.currentMonitor?.index ?? Main.layoutManager.primaryIndex;
        const workArea = Main.layoutManager.getWorkAreaForMonitor(monitorIndex);
        const [, natWidth] = this._hud.get_preferred_width(-1);
        const [, natHeight] = this._hud.get_preferred_height(natWidth);
        const width = Math.max(496, Math.round(natWidth));
        const height = Math.max(66, Math.round(natHeight));
        const margin = 28;

        let x = Math.round(workArea.x + (workArea.width - width) / 2);
        let y = Math.round(Math.max(workArea.y + margin, workArea.y + workArea.height - height - margin));

        if (this._customHudPos) {
            const maxX = Math.max(workArea.x, workArea.x + workArea.width - width);
            const maxY = Math.max(workArea.y, workArea.y + workArea.height - height);
            x = Math.min(Math.max(this._customHudPos.x, workArea.x), maxX);
            y = Math.min(Math.max(this._customHudPos.y, workArea.y), maxY);
        }

        this._hud.set_position(x, y);
    }

    _exportShellBridge() {
        const bridgeImpl = {
            GetClipboardTextAsync: (_params, invocation) => {
                try {
                    St.Clipboard.get_default().get_text(
                        St.ClipboardType.CLIPBOARD,
                        (_clipboard, text) => {
                            const hasText = text !== null && text !== undefined;
                            invocation.return_value(
                                new GLib.Variant('(bs)', [hasText, hasText ? text : ''])
                            );
                        }
                    );
                } catch (err) {
                    invocation.return_value(new GLib.Variant('(bs)', [false, '']));
                }
            },
            SetClipboardText: text => {
                try {
                    St.Clipboard.get_default().set_text(St.ClipboardType.CLIPBOARD, text ?? '');
                    return true;
                } catch (_err) {
                    return false;
                }
            },
            GetFocusedWindow: () => {
                const win = global.display.focus_window;
                const id = win ? win.get_id() >>> 0 : 0;
                const wmClass = win ? (win.get_wm_class() ?? '') : '';
                return [id, wmClass, this._pointerOverHud];
            },
        };

        this._shellBridgeExported = Gio.DBusExportedObject.wrapJSObject(
            SHELL_BRIDGE_IFACE_XML,
            bridgeImpl
        );
        this._shellBridgeExported.export(Gio.DBus.session, SHELL_BRIDGE_OBJECT_PATH);
    }

    _onDaemonAppeared() {
        this._disconnectDaemonProxy();
        this._daemonProxy = new DaemonProxy(
            Gio.DBus.session,
            DAEMON_BUS_NAME,
            DAEMON_OBJECT_PATH,
            (proxy, error) => {
                if (error || !proxy) {
                    return;
                }
                this._daemonConnected = true;

                this._uiSnapshotSigId = proxy.connectSignal(
                    'UiSnapshotChanged',
                    (_proxy, _sender, [snapshotJson]) => {
                        this._applyUiSnapshotJson(snapshotJson);
                    }
                );
                this._notificationSigId = proxy.connectSignal(
                    'NotificationRequested',
                    (_proxy, _sender, [title, body]) => {
                        Main.notify(title, body);
                    }
                );
                this._configPromptSigId = proxy.connectSignal(
                    'ConfigPromptRequested',
                    (_proxy, _sender, [reason]) => {
                        let mode = 'usageAttempt';
                        if (reason === 'startup') {
                            mode = 'startup';
                        } else if (reason === 'manual') {
                            mode = 'manual';
                        }
                        this._openConfigDialog(mode);
                    }
                );
                this._aboutRequestedSigId = proxy.connectSignal(
                    'AboutRequested',
                    () => {
                        this._showAboutDialog();
                    }
                );
                this._textDialogRequestedSigId = proxy.connectSignal(
                    'TextDialogRequested',
                    (_proxy, _sender, [dialogJson]) => {
                        try {
                            this._showTextEditDialog(JSON.parse(dialogJson));
                        } catch (_parseErr) {
                            // Ignore malformed dialog payload.
                        }
                    }
                );

                const uniqueName = Gio.DBus.session.get_unique_name() ?? '';
                proxy.RegisterShellBridgeRemote(uniqueName, () => {});
                proxy.GetAboutInfoRemote((result, err) => {
                    if (!err && result && result[0]) {
                        try {
                            this._aboutInfo = JSON.parse(result[0]);
                        } catch (_parseErr) {
                            this._aboutInfo = null;
                        }
                    }
                });
                proxy.GetUiSnapshotRemote((result, err) => {
                    if (!err && result && result[0]) {
                        this._applyUiSnapshotJson(result[0]);
                    }
                });
                this._updateIndicatorUi();
            }
        );
    }

    _onDaemonVanished() {
        this._daemonConnected = false;
        this._disconnectDaemonProxy();
        this._uiSnapshot = null;
        this._aboutInfo = null;
        this._lastTrayMenuJson = '';
        this._lastHudPillsJson = '';
        this._rebuildTrayMenu();
        this._updateIndicatorUi();
        this._updateHudUi();
    }

    _disconnectDaemonProxy() {
        if (this._daemonProxy) {
            if (this._uiSnapshotSigId) {
                this._daemonProxy.disconnectSignal(this._uiSnapshotSigId);
                this._uiSnapshotSigId = 0;
            }
            if (this._notificationSigId) {
                this._daemonProxy.disconnectSignal(this._notificationSigId);
                this._notificationSigId = 0;
            }
            if (this._configPromptSigId) {
                this._daemonProxy.disconnectSignal(this._configPromptSigId);
                this._configPromptSigId = 0;
            }
            if (this._aboutRequestedSigId) {
                this._daemonProxy.disconnectSignal(this._aboutRequestedSigId);
                this._aboutRequestedSigId = 0;
            }
            if (this._textDialogRequestedSigId) {
                this._daemonProxy.disconnectSignal(this._textDialogRequestedSigId);
                this._textDialogRequestedSigId = 0;
            }
            this._daemonProxy = null;
        }
    }

    _callDaemon(methodName, ...args) {
        if (!this._daemonProxy || !this._daemonConnected) {
            return;
        }
        const remoteMethod = `${methodName}Remote`;
        if (typeof this._daemonProxy[remoteMethod] === 'function') {
            this._daemonProxy[remoteMethod](...args, () => {});
        }
    }

    _onFocusWindowChanged() {
        if (!this._daemonConnected) {
            return;
        }
        const win = global.display.focus_window;
        if (!win) {
            return;
        }
        const id = win.get_id() >>> 0;
        const wmClass = win.get_wm_class() ?? '';
        this._callDaemon('NotifyFocusChanged', id, wmClass);
    }

    _applyUiSnapshotJson(snapshotJson) {
        try {
            this._uiSnapshot = JSON.parse(snapshotJson);
        } catch (_err) {
            return;
        }
        this._rebuildTrayMenu();
        this._updateIndicatorUi();
        this._updateHudUi();
    }

    _updateIndicatorUi() {
        if (!this._indicator) {
            return;
        }

        const connected = this._daemonConnected;
        const snapshot = this._uiSnapshot;
        const listening = connected && snapshot?.stage === 'listening';

        this._panelDot.remove_style_class_name('mesharet-panel-dot-listening');
        this._panelDot.remove_style_class_name('mesharet-panel-dot-speech');
        this._panelDot.remove_style_class_name('mesharet-panel-dot-processing');
        this._panelDot.remove_style_class_name('mesharet-panel-dot-offline');

        if (!connected) {
            this._panelDot.visible = true;
            this._panelDot.add_style_class_name('mesharet-panel-dot-offline');
        } else if (listening && snapshot?.hasSpeech) {
            this._panelDot.visible = true;
            this._panelDot.add_style_class_name('mesharet-panel-dot-speech');
        } else if (snapshot?.processing) {
            this._panelDot.visible = true;
            this._panelDot.add_style_class_name('mesharet-panel-dot-processing');
        } else if (listening) {
            this._panelDot.visible = true;
            this._panelDot.add_style_class_name('mesharet-panel-dot-listening');
        } else {
            this._panelDot.visible = false;
        }
    }

    _updateHudUi() {
        if (!this._hud) {
            return;
        }

        const hud = this._uiSnapshot?.hud;
        if (!hud?.visible || !this._daemonConnected) {
            this._stopHudDrag();
            this._hud.visible = false;
            if (this._hudTooltip) {
                this._hudTooltip.visible = false;
            }
            if (this._pointerOverHud) {
                this._pointerOverHud = false;
                this._callDaemon('NotifyHudPointerState', false);
            }
            return;
        }

        this._hud.remove_style_class_name('mesharet-hud-border-processing');
        this._hud.remove_style_class_name('mesharet-hud-border-attention');
        this._hud.remove_style_class_name('mesharet-hud-border-urgent');
        if (
            hud.borderTone === 'processing' ||
            hud.borderTone === 'attention' ||
            hud.borderTone === 'urgent'
        ) {
            this._hud.add_style_class_name(`mesharet-hud-border-${hud.borderTone}`);
        }

        this._hudDot.style_class = `mesharet-hud-dot mesharet-dot-tone-${hud.dotTone ?? 'positive'}`;
        this._hudTitle.text = hud.title ?? '';
        this._hudStatus.text = hud.statusText ?? '';
        this._rebuildHudPills(hud.pills);

        const wasHidden = !this._hud.visible;
        this._hud.visible = true;
        if (wasHidden) {
            this._positionHud();
        }
    }
}
