pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Editor de flows a pantalla completa (lienzo «Editor de flows»): paleta de
// canales, lienzo con rejilla de puntos, zoom y minimapa, y panel de
// propiedades del nodo o enlace seleccionado. Deshacer local hasta guardar.
Rectangle {
    id: editor

    property string flowId: ""
    property string flowName: ""
    property int editorPreset: 0
    property var nodeList: []
    property var edgeList: []
    property int nextNodeSeq: 1
    property int nextEdgeSeq: 1
    property int rev: 0
    property bool dirty: false
    property var undoStack: []

    property string selectedNode: ""
    property string selectedEdge: ""
    property string selectedBaseline: ""

    // Arrastre de un enlace nuevo.
    property bool tempActive: false
    property real tx1: 0
    property real ty1: 0
    property real tx2: 0
    property real ty2: 0
    property string edgeSourceId: ""
    property string hoverTargetId: ""

    property real panX: 0
    property real panY: 0
    property real zoom: 1
    readonly property real minZoom: 0.35
    readonly property real maxZoom: 2.5
    readonly property int grid: 20
    property string paletteQuery: ""

    readonly property bool isRunning: FlowManager.running && FlowManager.runningFlowId === editor.flowId
    readonly property bool livePreset: editor.editorPreset === PresetManager.activePreset

    signal closed

    color: Theme.bg

    function channelLabel(id) {
        if (editor.livePreset) {
            const ch = AudioEngine.channelAt(id);
            if (ch)
                return ch.name;
        }
        return qsTr("Channel %1").arg(id + 1);
    }

    // --- Carga y guardado ---
    function load(id) {
        editor.flowId = id;
        const data = FlowManager.flowData(id);
        editor.flowName = data.name !== undefined ? data.name : "";
        editor.editorPreset = data.preset !== undefined ? data.preset : 0;
        const nodes = [];
        let maxN = 0;
        for (const n of (data.nodes || [])) {
            nodes.push({
                "id": n.id,
                "channelId": n.channelId,
                "x": n.x !== undefined ? n.x : 0,
                "y": n.y !== undefined ? n.y : 0,
                "config": n.config !== undefined ? n.config : ({})
            });
            const num = parseInt(String(n.id).replace("n", ""));
            if (!isNaN(num) && num > maxN)
                maxN = num;
        }
        const edges = [];
        let maxE = 0;
        (data.edges || []).forEach((e, i) => {
            const trig = e.trigger || {};
            edges.push({
                "id": e.id !== undefined ? e.id : "e" + (i + 1),
                "from": e.from,
                "to": e.to,
                "triggerType": trig.type !== undefined ? trig.type : "immediate",
                "triggerSeconds": trig.seconds !== undefined ? trig.seconds : 0,
                "originAction": e.originAction !== undefined ? e.originAction : "none",
                "targetAction": e.targetAction !== undefined ? e.targetAction : "play"
            });
            const num = parseInt(String(e.id).replace("e", ""));
            if (!isNaN(num) && num > maxE)
                maxE = num;
        });
        editor.nodeList = nodes;
        editor.edgeList = edges;
        editor.nextNodeSeq = maxN + 1;
        editor.nextEdgeSeq = maxE + 1;
        startNode.x = data.startX !== undefined ? data.startX : 40;
        startNode.y = data.startY !== undefined ? data.startY : 220;
        editor.selectedNode = "";
        editor.selectedEdge = "";
        editor.tempActive = false;
        editor.undoStack = [];
        editor.dirty = false;
        editor.resetView();
        Qt.callLater(editor.refreshEdges);
    }

    function save() {
        editor.commitNodeConfig();
        const data = FlowManager.flowData(editor.flowId);
        data.name = editor.flowName;
        data.preset = editor.editorPreset;
        data.nodes = editor.nodeList.map(n => ({
                    "id": n.id,
                    "channelId": n.channelId,
                    "x": Math.round(n.x),
                    "y": Math.round(n.y),
                    "config": n.config || ({})
                }));
        data.edges = editor.edgeList.map(e => ({
                    "id": e.id,
                    "from": e.from,
                    "to": e.to,
                    "trigger": {
                        "type": e.triggerType,
                        "seconds": e.triggerSeconds
                    },
                    "originAction": e.originAction,
                    "targetAction": e.targetAction
                }));
        data.startX = Math.round(startNode.x);
        data.startY = Math.round(startNode.y);
        ControlCommands.updateFlow(editor.flowId, data);
        editor.dirty = false;
    }

    function requestClose() {
        if (editor.dirty)
            discardDialog.open();
        else
            editor.closed();
    }

    // --- Deshacer ---
    function snapshot() {
        return JSON.stringify({
            "nodes": editor.nodeList,
            "edges": editor.edgeList,
            "sx": startNode.x,
            "sy": startNode.y
        });
    }
    function pushUndo() {
        editor.commitNodeConfig();
        const s = editor.undoStack.slice();
        s.push(editor.snapshot());
        if (s.length > 100)
            s.shift();
        editor.undoStack = s;
        editor.dirty = true;
    }
    function undo() {
        if (editor.undoStack.length === 0)
            return;
        const s = editor.undoStack.slice();
        const state = JSON.parse(s.pop());
        editor.undoStack = s;
        editor.selectedNode = "";
        editor.selectedEdge = "";
        editor.nodeList = state.nodes;
        editor.edgeList = state.edges;
        startNode.x = state.sx;
        startNode.y = state.sy;
        editor.dirty = true;
        Qt.callLater(editor.refreshEdges);
    }

    // --- Nodos ---
    function snap(v) {
        return Math.max(0, Math.round(v / editor.grid) * editor.grid);
    }
    function addNode(channelId, px, py) {
        editor.pushUndo();
        const stagger = (editor.nodeList.length % 6) * editor.grid;
        const cx = px !== undefined ? px : (canvas.width / 2 - editor.panX) / editor.zoom - 84 + stagger;
        const cy = py !== undefined ? py : (canvas.height / 2 - editor.panY) / editor.zoom - 28 + stagger;
        const id = "n" + editor.nextNodeSeq++;
        editor.nodeList = editor.nodeList.concat([
            {
                "id": id,
                "channelId": channelId,
                "x": editor.snap(Math.min(flowContent.width - 168, cx)),
                "y": editor.snap(Math.min(flowContent.height - 56, cy)),
                "config": ({})
            }
        ]);
        editor.select(id, "");
        Qt.callLater(editor.refreshEdges);
    }
    function nodeById(id) {
        return editor.nodeList.find(n => n.id === id) || null;
    }
    function removeNode(id) {
        editor.pushUndo();
        if (editor.selectedNode === id)
            editor.selectedNode = "";
        editor.nodeList = editor.nodeList.filter(n => n.id !== id);
        editor.edgeList = editor.edgeList.filter(e => e.from !== id && e.to !== id);
        Qt.callLater(editor.refreshEdges);
    }
    // El nodo seleccionado se edita en FlowNodeConfig (borrador único).
    function commitNodeConfig() {
        const n = editor.nodeById(editor.selectedNode);
        if (n && nodePanel.loaded) {
            const cfg = FlowNodeConfig.toMap();
            // Contra la config tal como se cargó (normalizada), no contra la guardada:
            // así abrir un nodo de un flow antiguo no lo marca como modificado.
            if (JSON.stringify(cfg) !== editor.selectedBaseline) {
                n.config = cfg;
                editor.dirty = true;
            }
        }
    }
    function select(nodeId, edgeId) {
        editor.commitNodeConfig();
        nodePanel.loaded = false;
        editor.selectedNode = nodeId;
        editor.selectedEdge = edgeId;
        const n = editor.nodeById(nodeId);
        if (n) {
            const info = PresetManager.channelInfo(editor.editorPreset, n.channelId);
            const live = editor.livePreset ? AudioEngine.channelAt(n.channelId) : null;
            nodePanel.channelInfo = info;
            nodePanel.channelPeaks = live && live.filePath === info.filePath ? live.timeline.waveform : [];
            FlowNodeConfig.loadFromMap(n.config || ({}));
            FlowNodeConfig.setTrackDuration(info.durationSeconds || 0);
            editor.selectedBaseline = JSON.stringify(FlowNodeConfig.toMap());
            nodePanel.loaded = true;
        }
        editor.refreshEdges();
    }

    // Coloca los nodos por niveles desde el inicio, de izquierda a derecha.
    function autoLayout() {
        editor.pushUndo();
        const depth = {
            "start": 0
        };
        let frontier = ["start"];
        while (frontier.length > 0) {
            const next = [];
            for (const id of frontier) {
                for (const e of editor.edgeList) {
                    if (e.from === id && depth[e.to] === undefined) {
                        depth[e.to] = depth[id] + 1;
                        next.push(e.to);
                    }
                }
            }
            frontier = next;
        }
        const rows = {};
        const nodes = editor.nodeList.map(n => {
            const d = depth[n.id] !== undefined ? depth[n.id] : 1;
            const r = rows[d] || 0;
            rows[d] = r + 1;
            return {
                "id": n.id,
                "channelId": n.channelId,
                "x": 60 + d * 240,
                "y": 120 + r * 100,
                "config": n.config
            };
        });
        startNode.x = 60;
        startNode.y = 120;
        editor.nodeList = nodes;
        Qt.callLater(editor.refreshEdges);
    }

    // --- Enlaces ---
    function addEdge(from, to) {
        if (from === to || to === "start")
            return;
        if (editor.edgeList.some(e => e.from === from && e.to === to))
            return;
        editor.pushUndo();
        const id = "e" + editor.nextEdgeSeq++;
        editor.edgeList = editor.edgeList.concat([
            {
                "id": id,
                "from": from,
                "to": to,
                "triggerType": from === "start" ? "immediate" : "elapsed",
                "triggerSeconds": 0,
                "originAction": "none",
                "targetAction": "play"
            }
        ]);
        editor.select("", id);
    }
    function removeEdge(id) {
        editor.pushUndo();
        if (editor.selectedEdge === id)
            editor.selectedEdge = "";
        editor.edgeList = editor.edgeList.filter(e => e.id !== id);
        Qt.callLater(editor.refreshEdges);
    }
    function edgeById(id) {
        return editor.edgeList.find(e => e.id === id) || null;
    }
    function updateEdge(id, patch) {
        editor.pushUndo();
        editor.edgeList = editor.edgeList.map(e => {
            if (e.id !== id)
                return e;
            const merged = Object.assign({}, e);
            for (const k in patch)
                merged[k] = patch[k];
            return merged;
        });
        Qt.callLater(editor.refreshEdges);
    }
    function edgeSummary(e) {
        const origin = e.originAction === "fadeOut" ? "↘ " : (e.originAction === "stop" ? "■ " : "");
        const target = e.targetAction === "fadeIn" ? "↗" : "▶";
        let when = "";
        if (e.triggerType === "elapsed")
            when = " " + Fmt.number(e.triggerSeconds, 1) + " s";
        else if (e.triggerType === "beforeEnd")
            when = " " + qsTr("end") + " −" + Fmt.number(e.triggerSeconds, 1) + " s";
        else if (e.triggerType === "finish")
            when = " " + qsTr("end");
        return origin + target + when;
    }

    function beginEdge(sourceId, cx, cy) {
        editor.edgeSourceId = sourceId;
        editor.tempActive = true;
        editor.tx1 = cx;
        editor.ty1 = cy;
        editor.tx2 = cx;
        editor.ty2 = cy;
        editor.hoverTargetId = "";
        editor.refreshEdges();
    }
    function dragEdge(cx, cy) {
        editor.tx2 = cx;
        editor.ty2 = cy;
        const target = editor.nodeAt(cx, cy);
        editor.hoverTargetId = target !== editor.edgeSourceId ? target : "";
        editor.refreshEdges();
    }
    function dropEdge(cx, cy) {
        const target = editor.nodeAt(cx, cy);
        editor.tempActive = false;
        editor.hoverTargetId = "";
        if (target !== "" && target !== editor.edgeSourceId)
            editor.addEdge(editor.edgeSourceId, target);
        editor.refreshEdges();
    }
    function itemFor(id) {
        if (id === "start")
            return startNode;
        for (let i = 0; i < nodesRepeater.count; ++i) {
            const it = nodesRepeater.itemAt(i);
            if (it && it.nodeId === id)
                return it;
        }
        return null;
    }
    function outputPoint(id) {
        const it = editor.itemFor(id);
        return it ? Qt.point(it.x + it.width, it.y + it.height / 2) : null;
    }
    function inputPoint(id) {
        const it = editor.itemFor(id);
        return it ? Qt.point(it.x, it.y + it.height / 2) : null;
    }
    function nodeAt(x, y) {
        const pad = 16;
        for (let i = 0; i < nodesRepeater.count; ++i) {
            const it = nodesRepeater.itemAt(i);
            if (it && x >= it.x - pad && x <= it.x + it.width + pad && y >= it.y - pad && y <= it.y + it.height + pad)
                return it.nodeId;
        }
        return "";
    }
    function refreshEdges() {
        edgeCanvas.requestPaint();
        editor.rev++;
    }

    // --- Vista ---
    function panBy(dx, dy) {
        editor.panX += dx;
        editor.panY += dy;
    }
    function applyZoom(factor, cx, cy) {
        const z0 = editor.zoom;
        const z1 = Math.max(editor.minZoom, Math.min(editor.maxZoom, z0 * factor));
        if (z1 === z0)
            return;
        const ratio = z1 / z0;
        editor.panX = cx - (cx - editor.panX) * ratio;
        editor.panY = cy - (cy - editor.panY) * ratio;
        editor.zoom = z1;
    }
    function resetView() {
        editor.panX = 0;
        editor.panY = 0;
        editor.zoom = 1;
    }

    Shortcut {
        sequences: [StandardKey.Undo]
        enabled: editor.visible
        onActivated: editor.undo()
    }
    Shortcut {
        sequence: "Delete"
        enabled: editor.visible && !(editor.Window.activeFocusItem && editor.Window.activeFocusItem.cursorPosition !== undefined)
        onActivated: {
            if (editor.selectedEdge !== "")
                editor.removeEdge(editor.selectedEdge);
            else if (editor.selectedNode !== "")
                editor.removeNode(editor.selectedNode);
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // --- Cabecera ---
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            color: Theme.panel
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.s3
                anchors.rightMargin: Theme.s4
                spacing: Theme.s2
                LButton {
                    variant: "tertiary"
                    iconPath: Icons.back
                    text: qsTr("Mixer")
                    onClicked: editor.requestClose()
                }
                Rectangle {
                    implicitWidth: 1
                    implicitHeight: 24
                    color: Theme.border
                }
                LTextField {
                    Layout.preferredWidth: 240
                    text: editor.flowName
                    accessibleName: qsTr("Flow name")
                    onEditingFinished: if (text !== editor.flowName) {
                        editor.flowName = text;
                        editor.dirty = true;
                    }
                }
                LStatusChip {
                    visible: editor.isRunning
                    text: qsTr("Running")
                    tone: Theme.playing
                    textColor: Theme.playingText
                }
                LStatusChip {
                    visible: editor.dirty
                    text: qsTr("Unsaved changes")
                    tone: Theme.paused
                    textColor: Theme.pausedText
                }
                Item {
                    Layout.fillWidth: true
                }
                LButton {
                    variant: "tertiary"
                    iconPath: Icons.undo
                    text: qsTr("Undo")
                    enabled: editor.undoStack.length > 0
                    onClicked: editor.undo()
                }
                LButton {
                    variant: "tertiary"
                    iconPath: Icons.grid
                    text: qsTr("Arrange")
                    enabled: editor.nodeList.length > 0
                    onClicked: editor.autoLayout()
                }
                LButton {
                    visible: editor.isRunning
                    variant: "danger"
                    iconPath: Icons.stop
                    text: qsTr("Stop flow")
                    onClicked: ControlCommands.stopFlow()
                }
                LButton {
                    visible: !editor.isRunning
                    iconPath: Icons.play
                    text: qsTr("Run")
                    enabled: !FlowManager.running && editor.edgeList.length > 0
                    onClicked: {
                        editor.save();
                        ControlCommands.runFlow(editor.flowId);
                    }
                }
                LButton {
                    variant: "primary"
                    text: qsTr("Save")
                    enabled: editor.dirty
                    onClicked: editor.save()
                }
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.border
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // --- Paleta ---
            Rectangle {
                Layout.preferredWidth: 240
                Layout.fillHeight: true
                color: Theme.panel
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.s3
                    spacing: Theme.s2
                    LTextField {
                        Layout.fillWidth: true
                        iconPath: Icons.search
                        placeholderText: qsTr("Search channels")
                        onTextChanged: editor.paletteQuery = text.toLowerCase()
                    }
                    LSectionTitle {
                        Layout.topMargin: Theme.s2
                        text: qsTr("Channels of preset %1").arg(editor.editorPreset + 1)
                    }
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Click or drag a channel onto the canvas. Connect nodes from the round output port.")
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.WordWrap
                    }
                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 2
                        model: AudioEngine.channelCount
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        delegate: Rectangle {
                            id: pal
                            required property int index
                            readonly property string label: editor.channelLabel(index)
                            readonly property bool used: editor.nodeList.some(n => n.channelId === index)
                            width: ListView.view.width
                            height: visible ? 34 : 0
                            visible: editor.paletteQuery.length === 0 || label.toLowerCase().indexOf(editor.paletteQuery) >= 0
                            radius: Theme.radiusControl
                            color: palMouse.containsMouse ? Theme.raised : "transparent"
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: Theme.s2
                                anchors.rightMargin: Theme.s2
                                Text {
                                    text: pal.index + 1
                                    color: Theme.textMuted
                                    font.family: Theme.monoFamily
                                    font.pixelSize: Theme.fontSmall
                                    Layout.preferredWidth: 20
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: pal.label
                                    color: Theme.text
                                    elide: Text.ElideRight
                                }
                                Text {
                                    visible: pal.used
                                    text: qsTr("in use")
                                    color: Theme.textMuted
                                    font.pixelSize: Theme.fontSmall
                                }
                            }
                            MouseArea {
                                id: palMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                property point pressPos
                                onPressed: m => pressPos = Qt.point(m.x, m.y)
                                onReleased: m => {
                                    const p = mapToItem(canvas, m.x, m.y);
                                    if (p.x >= 0 && p.y >= 0 && p.x < canvas.width && p.y < canvas.height)
                                        editor.addNode(pal.index, (p.x - editor.panX) / editor.zoom - 84, (p.y - editor.panY) / editor.zoom - 28);
                                    else if (Math.abs(m.x - pressPos.x) < 4 && Math.abs(m.y - pressPos.y) < 4)
                                        editor.addNode(pal.index);
                                }
                            }
                        }
                    }
                }
                Rectangle {
                    anchors.right: parent.right
                    width: 1
                    height: parent.height
                    color: Theme.border
                }
            }

            // --- Lienzo ---
            Item {
                id: canvas
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                MouseArea {
                    id: panArea
                    anchors.fill: parent
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.ArrowCursor
                    property real lastX: 0
                    property real lastY: 0
                    property bool moved_: false
                    onPressed: mouse => {
                        lastX = mouse.x;
                        lastY = mouse.y;
                        moved_ = false;
                    }
                    onPositionChanged: mouse => {
                        editor.panBy(mouse.x - lastX, mouse.y - lastY);
                        lastX = mouse.x;
                        lastY = mouse.y;
                        moved_ = true;
                    }
                    onReleased: if (!moved_)
                        editor.select("", "")
                }
                WheelHandler {
                    id: wheel
                    onWheel: event => {
                        if (event.modifiers & Qt.ControlModifier)
                            editor.applyZoom(event.angleDelta.y > 0 ? 1.15 : 1 / 1.15, wheel.point.position.x, wheel.point.position.y);
                        else if (event.modifiers & Qt.ShiftModifier)
                            editor.panBy(event.angleDelta.y, event.angleDelta.x);
                        else
                            editor.panBy(event.angleDelta.x, event.angleDelta.y);
                    }
                }

                Item {
                    id: flowContent
                    x: editor.panX
                    y: editor.panY
                    width: 2400
                    height: 1600
                    transformOrigin: Item.TopLeft
                    scale: editor.zoom

                    // Rejilla de puntos (se pinta una vez).
                    Canvas {
                        id: dotGrid
                        anchors.fill: parent
                        renderStrategy: Canvas.Cooperative
                        onPaint: {
                            const ctx = getContext("2d");
                            ctx.reset();
                            ctx.fillStyle = Theme.border;
                            for (let x = 0; x < width; x += editor.grid)
                                for (let y = 0; y < height; y += editor.grid)
                                    ctx.fillRect(x - 1, y - 1, 2, 2);
                        }
                        Connections {
                            target: Theme
                            function onLightChanged() {
                                dotGrid.requestPaint();
                            }
                        }
                    }

                    Canvas {
                        id: edgeCanvas
                        anchors.fill: parent
                        onPaint: {
                            const ctx = getContext("2d");
                            ctx.reset();
                            ctx.lineWidth = 2;
                            const curve = (a, b) => {
                                const dx = Math.max(40, Math.abs(b.x - a.x) / 2);
                                ctx.beginPath();
                                ctx.moveTo(a.x, a.y);
                                ctx.bezierCurveTo(a.x + dx, a.y, b.x - dx, b.y, b.x, b.y);
                                ctx.stroke();
                            };
                            for (const e of editor.edgeList) {
                                const a = editor.outputPoint(e.from);
                                const b = editor.inputPoint(e.to);
                                if (!a || !b)
                                    continue;
                                const src = editor.nodeById(e.from);
                                const live = editor.isRunning && editor.livePreset && src && FlowManager.activeChannels.indexOf(src.channelId) >= 0;
                                ctx.strokeStyle = e.id === editor.selectedEdge ? Theme.accent : (live ? Theme.playing : Theme.borderActive);
                                ctx.lineWidth = e.id === editor.selectedEdge ? 3 : 2;
                                curve(a, b);
                            }
                            if (editor.tempActive) {
                                ctx.strokeStyle = Theme.accent;
                                ctx.lineWidth = 2;
                                ctx.setLineDash([6, 4]);
                                curve(Qt.point(editor.tx1, editor.ty1), Qt.point(editor.tx2, editor.ty2));
                                ctx.setLineDash([]);
                            }
                        }
                        Connections {
                            target: FlowManager
                            function onActiveChannelsChanged() {
                                edgeCanvas.requestPaint();
                            }
                        }
                    }

                    FlowNodeItem {
                        id: startNode
                        nodeId: "start"
                        label: qsTr("Start")
                        detail: qsTr("GO / Run")
                        isStart: true
                        grid: editor.grid
                        onMoved: editor.refreshEdges()
                        onClicked: editor.select("", "")
                        onDragFinished: editor.dirty = true
                        onEdgeStartRequested: (cx, cy) => editor.beginEdge("start", cx, cy)
                        onEdgeDragging: (cx, cy) => editor.dragEdge(cx, cy)
                        onEdgeDropped: (cx, cy) => editor.dropEdge(cx, cy)
                    }

                    Repeater {
                        id: nodesRepeater
                        model: editor.nodeList
                        delegate: FlowNodeItem {
                            id: nodeItem
                            required property var modelData
                            required property int index
                            nodeId: modelData.id
                            channelId: modelData.channelId
                            label: editor.channelLabel(modelData.channelId)
                            detail: live ? qsTr("Playing") : qsTr("Channel %1").arg(modelData.channelId + 1)
                            selected: editor.selectedNode === nodeId
                            live: editor.isRunning && editor.livePreset && FlowManager.activeChannels.indexOf(modelData.channelId) >= 0
                            inputHighlighted: editor.tempActive && editor.hoverTargetId === nodeId
                            grid: editor.grid
                            Component.onCompleted: {
                                x = modelData.x;
                                y = modelData.y;
                            }
                            onMoved: editor.refreshEdges()
                            onClicked: if (editor.selectedNode !== nodeId)
                                editor.select(nodeId, "")
                            onDragFinished: {
                                const n = editor.nodeList[index];
                                if (n && (n.x !== x || n.y !== y)) {
                                    editor.pushUndo();
                                    n.x = x;
                                    n.y = y;
                                }
                                editor.refreshEdges();
                            }
                            onEdgeStartRequested: (cx, cy) => editor.beginEdge(nodeId, cx, cy)
                            onEdgeDragging: (cx, cy) => editor.dragEdge(cx, cy)
                            onEdgeDropped: (cx, cy) => editor.dropEdge(cx, cy)
                        }
                    }

                    // Etiqueta de cada enlace (clic para seleccionarlo).
                    Repeater {
                        model: editor.edgeList
                        delegate: Rectangle {
                            id: marker
                            required property var modelData
                            readonly property point mid: {
                                editor.rev;
                                const a = editor.outputPoint(modelData.from);
                                const b = editor.inputPoint(modelData.to);
                                return (a && b) ? Qt.point((a.x + b.x) / 2, (a.y + b.y) / 2) : Qt.point(-100, -100);
                            }
                            readonly property bool sel: editor.selectedEdge === modelData.id
                            x: mid.x - width / 2
                            y: mid.y - height / 2
                            width: summary.implicitWidth + 14
                            height: 22
                            radius: 11
                            visible: mid.x >= 0
                            color: sel ? Theme.accent : Theme.raised
                            border.color: sel ? Theme.accent : Theme.borderActive
                            Text {
                                id: summary
                                anchors.centerIn: parent
                                text: editor.edgeSummary(marker.modelData)
                                color: marker.sel ? Theme.textOnAccent : Theme.text
                                font.family: Theme.monoFamily
                                font.pixelSize: Theme.fontSmall
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: editor.select("", marker.modelData.id)
                            }
                        }
                    }
                }

                Column {
                    anchors.centerIn: parent
                    spacing: Theme.s2
                    visible: editor.nodeList.length === 0
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("Empty flow")
                        color: Theme.text
                        font.pixelSize: Theme.fontMid
                        font.weight: Font.DemiBold
                    }
                    Text {
                        text: qsTr("Add channels from the left and connect them from the start point.")
                        color: Theme.textSecondary
                    }
                }

                // Zoom
                Row {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: Theme.s3
                    spacing: 4
                    LButton {
                        compact: true
                        iconPath: Icons.minus
                        accessibleName: qsTr("Zoom out")
                        onClicked: editor.applyZoom(1 / 1.15, canvas.width / 2, canvas.height / 2)
                    }
                    LButton {
                        compact: true
                        mono: true
                        text: Math.round(editor.zoom * 100) + " %"
                        accessibleName: qsTr("Reset zoom")
                        onClicked: editor.resetView()
                    }
                    LButton {
                        compact: true
                        iconPath: Icons.plus
                        accessibleName: qsTr("Zoom in")
                        onClicked: editor.applyZoom(1.15, canvas.width / 2, canvas.height / 2)
                    }
                }

                // Minimapa
                Rectangle {
                    id: minimap
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: Theme.s3
                    width: 180
                    height: 120
                    radius: Theme.radiusButton
                    color: Theme.tint(Theme.panel, 0.92)
                    border.color: Theme.border
                    readonly property real k: Math.min(width / flowContent.width, height / flowContent.height)
                    Item {
                        anchors.fill: parent
                        Rectangle {
                            x: startNode.x * minimap.k
                            y: startNode.y * minimap.k
                            width: startNode.width * minimap.k
                            height: startNode.height * minimap.k
                            color: Theme.accent
                        }
                        Repeater {
                            model: editor.nodeList
                            delegate: Rectangle {
                                required property var modelData
                                readonly property var item: (editor.rev, editor.itemFor(modelData.id))
                                x: (item ? item.x : modelData.x) * minimap.k
                                y: (item ? item.y : modelData.y) * minimap.k
                                width: 168 * minimap.k
                                height: 56 * minimap.k
                                color: editor.selectedNode === modelData.id ? Theme.accent : Theme.textSecondary
                            }
                        }
                        Rectangle {
                            x: -editor.panX / editor.zoom * minimap.k
                            y: -editor.panY / editor.zoom * minimap.k
                            width: canvas.width / editor.zoom * minimap.k
                            height: canvas.height / editor.zoom * minimap.k
                            color: "transparent"
                            border.color: Theme.text
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        function jump(m) {
                            editor.panX = -(m.x / minimap.k) * editor.zoom + canvas.width / 2;
                            editor.panY = -(m.y / minimap.k) * editor.zoom + canvas.height / 2;
                        }
                        onPressed: m => jump(m)
                        onPositionChanged: m => jump(m)
                    }
                }
            }

            // --- Propiedades ---
            Rectangle {
                Layout.preferredWidth: 320
                Layout.fillHeight: true
                color: Theme.panel
                Rectangle {
                    width: 1
                    height: parent.height
                    color: Theme.border
                }
                ScrollView {
                    id: propScroll
                    anchors.fill: parent
                    anchors.leftMargin: 1
                    contentWidth: availableWidth
                    clip: true
                    ColumnLayout {
                        width: propScroll.availableWidth - 2 * Theme.s4
                        x: Theme.s4
                        y: Theme.s4
                        spacing: Theme.s3

                        // Sin selección: datos del flow.
                        ColumnLayout {
                            visible: editor.selectedNode === "" && editor.selectedEdge === ""
                            Layout.fillWidth: true
                            spacing: Theme.s3
                            Text {
                                text: qsTr("Flow")
                                color: Theme.text
                                font.pixelSize: Theme.fontMid
                                font.weight: Font.DemiBold
                            }
                            FieldRowLite {
                                label: qsTr("Preset")
                                LComboBox {
                                    Layout.preferredWidth: 150
                                    enabled: editor.nodeList.length === 0
                                    accessibleName: qsTr("Preset")
                                    model: PresetManager.presets.map((p, i) => (i + 1) + " · " + p.name)
                                    currentIndex: editor.editorPreset
                                    onActivated: i => {
                                        editor.editorPreset = i;
                                        editor.dirty = true;
                                    }
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                text: editor.nodeList.length > 0 ? qsTr("The preset can only change while the flow is empty.") : qsTr("A flow plays the channels of one preset.")
                                color: Theme.textSecondary
                                font.pixelSize: Theme.fontSmall
                                wrapMode: Text.WordWrap
                            }
                            Text {
                                Layout.fillWidth: true
                                Layout.topMargin: Theme.s2
                                text: qsTr("Select a node to configure how its channel starts, or a link to set when it fires. Delete removes the selection; Ctrl+Z undoes.")
                                color: Theme.textSecondary
                                font.pixelSize: 12
                                wrapMode: Text.WordWrap
                            }
                        }

                        // Enlace seleccionado.
                        EdgeProperties {
                            visible: editor.selectedEdge !== ""
                            Layout.fillWidth: true
                            edge: (editor.edgeList, editor.edgeById(editor.selectedEdge))
                            fromLabel: edge ? (edge.from === "start" ? qsTr("Start") : editor.channelLabel((editor.nodeById(edge.from) || {}).channelId)) : ""
                            toLabel: edge ? editor.channelLabel((editor.nodeById(edge.to) || {}).channelId) : ""
                            onEdited: patch => editor.updateEdge(editor.selectedEdge, patch)
                            onDeleted: editor.removeEdge(editor.selectedEdge)
                        }

                        // Nodo seleccionado.
                        NodeProperties {
                            id: nodePanel
                            visible: editor.selectedNode !== "" && loaded
                            Layout.fillWidth: true
                            title: editor.selectedNode !== "" ? editor.channelLabel((editor.nodeById(editor.selectedNode) || {}).channelId) : ""
                            onEdited: editor.dirty = true
                            onDeleted: editor.removeNode(editor.selectedNode)
                        }
                    }
                }
            }
        }
    }

    LDialog {
        id: discardDialog
        title: qsTr("Discard changes?")
        message: qsTr("The flow has unsaved changes.")
        acceptText: qsTr("Discard")
        dangerous: true
        onAccepted: editor.closed()
    }

    component FieldRowLite: RowLayout {
        id: lite
        property string label: ""
        Layout.fillWidth: true
        Text {
            Layout.fillWidth: true
            text: lite.label
            color: Theme.text
        }
    }
}
