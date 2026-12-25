// SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

DfSheet {
    id: prompt

    required property var job
    signal acceptedTransfer()
    readonly property bool pending: !!job?.pending
    closePolicy: Popup.NoAutoClose
    onPendingChanged: {
        if (pending) {
            open()
        } else {
            folder.close()
            close()
        }
    }
    function receive(path) {
        if (pending) {
            job.accept(path)
            if (!pending)
                acceptedTransfer()
        }
    }

    FolderDialog {
        id: folder
        property double offerId
        title: qsTr("选择接收文件夹")
        onAccepted: {
            if (prompt.job.offerId === offerId)
                prompt.receive(selectedFolder)
        }
    }

    contentItem: ColumnLayout {
        spacing: 14
        DfText {
            Layout.fillWidth: true
            text: qsTr("接收来自 %1 的投送？").arg(prompt.job?.peer || "")
            wrapMode: Text.Wrap
            font.pixelSize: 19
            font.weight: Font.DemiBold
        }
        DfText {
            Layout.fillWidth: true
            text: (prompt.job?.folderMode ? qsTr("文件夹 · ") : "") + (prompt.job?.title || "")
                  + " · " + Qt.locale().formattedDataSize(prompt.job?.size || 0)
            wrapMode: Text.Wrap
            color: Theme.muted
        }
        DfText {
            Layout.fillWidth: true
            visible: !!text
            text: prompt.job?.error || ""
            wrapMode: Text.Wrap
            color: Theme.red
        }
        RowLayout {
            DfButton {
                Layout.fillWidth: true
                text: qsTr("拒绝")
                objectName: "declineTransfer"
                onClicked: prompt.job.cancel()
            }
            DfButton {
                Layout.fillWidth: true
                text: prompt.job?.textMode ? qsTr("接收文本") : qsTr("选择文件夹并接收")
                objectName: "acceptTransfer"
                kind: "primary"
                onClicked: {
                    if (prompt.job.textMode) {
                        prompt.receive("")
                    } else {
                        folder.offerId = prompt.job.offerId
                        folder.open()
                    }
                }
            }
        }
    }
}
