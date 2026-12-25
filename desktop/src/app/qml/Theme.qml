pragma Singleton
import QtQuick

// The web app's dark colours and sizes (frontend/src/index.css).
QtObject {
    readonly property color background: "#0a0a0a"
    readonly property color card: "#171717"
    readonly property color popover: "#1f1f1f"
    readonly property color accent: "#262626"
    readonly property color hover: "#2e2e2e"
    readonly property color text: "#fafafa"
    readonly property color muted: "#a1a1a1"
    readonly property color faint: "#737373"
    readonly property color border: "#2a2a2a"
    readonly property color input: "#3a3a3a"
    readonly property color primary: "#e5e5e5"
    readonly property color primaryText: "#171717"
    readonly property color destructive: "#ff6467"
    readonly property color playhead: "#ef4444"
    readonly property color agent: "#a78bfa"
    readonly property color warning: "#fbbf24"
    readonly property color proposal: "#7dd3fc"
    readonly property color ready: "#34d399"
    readonly property int radius: 6
    readonly property int small: 11
    readonly property int normal: 12
    readonly property int large: 14
    readonly property int headerWidth: 188
}
